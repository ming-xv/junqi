#include "junqi/belief.hpp"
#include <algorithm>
#include <cmath>

namespace jq {
namespace {
using Domains = std::array<std::uint16_t,25>;
using Edges = std::array<std::array<int,25>,25>;
void tick(Budget* budget) { if (budget && !budget->consume()) throw DeadlineExceeded{}; }
bool valid(const Domains& d) {
    for (auto mask : d) if (!mask || (mask & ~Belief::kAllTypes)) return false;
    return true;
}
std::array<int,25> slots() {
    std::array<int,25> result{}; int n=0;
    for (int t=0;t<12;++t) for (int i=0;i<Belief::initial_counts[t];++i) result[n++]=t;
    return result;
}
bool augment(int id,const Edges& edges,const std::array<int,25>& degree,
             std::array<int,25>& owner,std::array<bool,25>& seen,Budget* budget) {
    tick(budget);
    for (int j=0;j<degree[id];++j) {
        int slot=edges[id][j];
        if (seen[slot]) continue;
        seen[slot]=true;
        if (owner[slot]<0 || augment(owner[slot],edges,degree,owner,seen,budget)) {
            owner[slot]=id; return true;
        }
    }
    return false;
}
bool matchEdges(const Edges& edges,const std::array<int,25>& degree,
                const std::array<int,25>& order,const std::array<int,25>& slotType,
                std::array<int,25>& out,Budget* budget) {
    std::array<int,25> owner{}; owner.fill(-1);
    for (int id:order) {
        std::array<bool,25> seen{};
        if (!augment(id,edges,degree,owner,seen,budget)) return false;
    }
    std::array<int,25> complete{};
    for (int s=0;s<25;++s) complete[owner[s]]=slotType[s];
    out=complete; return true;
}
bool match(const Domains& d,std::array<int,25>& out,Budget* budget) {
    tick(budget);
    if (!valid(d)) return false;
    const auto slotType=slots(); Edges edges{};
    std::array<int,25> degree{},order{};
    for (int id=0;id<25;++id) {
        tick(budget); order[id]=id;
        for (int s=0;s<25;++s) if (d[id] & (1u<<slotType[s])) edges[id][degree[id]++]=s;
    }
    std::stable_sort(order.begin(),order.end(),[&](int a,int b) {return degree[a]<degree[b];});
    return matchEdges(edges,degree,order,slotType,out,budget);
}
}
Belief::Belief() {
    domain.fill(kAllTypes);
    for (auto& row:weight) row.fill(1.0);
}
bool Belief::constrain(int id,std::uint16_t mask,Budget* budget) {
    if (id<0 || id>=25 || (mask & ~kAllTypes)) return false;
    auto proposed=domain; proposed[id] &= mask;
    std::array<int,25> witness{};
    if (!match(proposed,witness,budget)) return false;
    domain=proposed; return true;
}
bool Belief::feasible(Budget* budget) const {
    std::array<int,25> witness{}; return match(domain,witness,budget);
}
bool Belief::propagate(Budget* budget) {
    std::array<int,25> witness{};
    if (!match(domain,witness,budget)) return false;
    auto pruned=domain;
    // An edge survives iff some complete inventory matching contains it.
    // Testing every unsupported edge against the original graph is exact GAC;
    // no feasible assignment is removed, so one pass is a fixed point.
    for (int id=0;id<25;++id) for (int t=0;t<12;++t) {
        tick(budget); const auto bit=std::uint16_t(1u<<t);
        if (!(domain[id]&bit) || witness[id]==t) continue;
        auto forced=domain; forced[id]=bit; std::array<int,25> ignored{};
        if (!match(forced,ignored,budget)) pruned[id] &= ~bit;
    }
    domain=pruned; return true;
}
bool Belief::sample(std::mt19937_64& rng,std::array<int,25>& out,Budget* budget) const {
    tick(budget); if (!valid(domain)) return false;
    Edges edges{}; std::array<int,25> degree{},order{}; const auto slotType=slots();
    for (int id=0;id<25;++id) {
        tick(budget); order[id]=id; std::array<double,12> priority{};
        for (int t=0;t<12;++t) {
            const double u=(double(rng()>>12)+0.5)/4503599627370496.0;
            const double raw=weight[id][t];
            const double w=std::isfinite(raw)&&raw>0?std::max(1e-9,std::min(1e9,raw)):1e-9;
            priority[t]=-std::log(u)/w;
        }
        for (int s=0;s<25;++s) if (domain[id] & (1u<<slotType[s])) edges[id][degree[id]++]=s;
        std::sort(edges[id].begin(),edges[id].begin()+degree[id],[&](int a,int b) {
            return priority[slotType[a]]!=priority[slotType[b]]
                ? priority[slotType[a]]<priority[slotType[b]] : a<b;
        });
    }
    for (int i=24;i>0;--i) std::swap(order[i],order[rng()%unsigned(i+1)]);
    std::stable_sort(order.begin(),order.end(),[&](int a,int b) {return degree[a]<degree[b];});
    return matchEdges(edges,degree,order,slotType,out,budget);
}
bool Belief::sampleConditional(std::mt19937_64& rng,std::array<int,25>& out,Budget* budget) const {
    tick(budget); if (!valid(domain)) return false;
    // Residual supply per type; every draw consumes one unit, and the draws end
    // with the inventory exactly exhausted because both sides sum to 25.
    std::array<int,12> supply=initial_counts;
    std::array<int,25> order{},assigned{};
    assigned.fill(-1);
    for (int i=0;i<25;++i) order[std::size_t(i)]=i;
    for (int i=24;i>0;--i) std::swap(order[std::size_t(i)],order[rng()%unsigned(i+1)]);
    // Most constrained tokens draw first: an easy token that eats the last Mine
    // slots can strand a token whose domain holds nothing else.
    std::stable_sort(order.begin(),order.end(),[&](int a,int b) {
        return __builtin_popcount(unsigned(domain[a]&kAllTypes)) <
               __builtin_popcount(unsigned(domain[b]&kAllTypes));
    });
    std::array<double,12> chance{};
    for (int k=0;k<25;++k) {
        tick(budget);
        const int id=order[std::size_t(k)];
        double total=0.0;
        for (int t=0;t<12;++t) {
            chance[std::size_t(t)]=0.0;
            if (!(domain[id]&(1u<<t)) || supply[std::size_t(t)]<=0) continue;
            const double raw=weight[id][std::size_t(t)];
            chance[std::size_t(t)]=std::isfinite(raw)&&raw>0?std::max(1e-9,std::min(1e9,raw)):1e-9;
            total+=chance[std::size_t(t)];
        }
        if (total<=0.0) return sample(rng,out,budget); // dead end: exact matching fallback
        double u=((double(rng()>>12)+0.5)/4503599627370496.0)*total;
        int pick=-1;
        for (int t=0;t<12;++t) {
            if (chance[std::size_t(t)]<=0.0) continue;
            u-=chance[std::size_t(t)];
            if (u<=0.0) { pick=t; break; }
            pick=t; // keep the last feasible type as a floating-point backstop
        }
        if (pick<0) return sample(rng,out,budget);
        assigned[std::size_t(id)]=pick;
        --supply[std::size_t(pick)];
    }
    for (int id=0;id<25;++id) if (assigned[std::size_t(id)]<0) return sample(rng,out,budget);
    out=assigned; return true;
}
}
