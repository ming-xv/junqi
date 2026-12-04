#include "junqi/observation.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace jq {
namespace {
void tick(Budget* budget) { if (budget && !budget->consume()) throw DeadlineExceeded{}; }
void restrictDomain(Belief& b,int id,std::uint16_t mask) {
    if (id<0 || id>=25) throw std::runtime_error("missing public enemy token");
    b.domain[id] &= mask;
    if (!b.domain[id]) throw std::runtime_error("contradictory public identity evidence");
}
}
Observer::Observer() { enemy.fill(-1); ownToken.fill(-1); }
void Observer::reset(const std::string& layout,Budget* budget) {
    tick(budget);
    if (!validLayout(layout)) throw std::runtime_error("invalid own deployment");
    Observer next; next.initialLayout=layout; int id=0,k=0;
    for (int s=0;s<30;++s) if (!camp(s)) {
        next.enemy[s]=id; next.board.cells[s]=-1; std::uint16_t mask=Belief::kAllTypes;
        if (!hq(s)) mask &= ~(1u<<Flag);
        if (row(s)>1) mask &= ~(1u<<Mine);
        if (row(s)==5) mask &= ~(1u<<Bomb);
        next.belief.domain[id++]=mask;
    }
    for (int s=30;s<60;++s) if (!camp(s)) {
        next.ownToken[s]=k; next.board.cells[s]=std::int8_t(layout[k++]-'a'+1);
    }
    if (!next.belief.propagate(budget)) throw std::runtime_error("infeasible initial inventory");
    next.remember(); *this=std::move(next);
}
void Observer::remember() {
    std::uint64_t h=1469598103934665603ULL;
    auto feed=[&](unsigned v) { h^=v; h*=1099511628211ULL; };
    feed(unsigned(board.turn));
    for (int s=0;s<N;++s) {
        feed(unsigned(board.cells[s]+13)); feed(unsigned(enemy[s]+1));
    }
    publicHistory.push_back(h);
    if (publicHistory.size()>120) publicHistory.erase(publicHistory.begin());
}
void Observer::observe(Move m,int result,bool ownMove,const std::vector<std::string>& flags,Budget* budget) {
    tick(budget); Observer next=*this;
    next.update(m,result,ownMove,flags,budget);
    next.events.push_back({m,result,ownMove,flags}); *this=std::move(next);
}
void Observer::observeForSearch(Move m,int result,bool ownMove,const std::vector<std::string>& flags,Budget* budget) {
    tick(budget); Observer next=*this;
    next.update(m,result,ownMove,flags,budget,false);
    next.events.push_back({m,result,ownMove,flags}); *this=std::move(next);
}
void Observer::update(Move m,int result,bool ownMove,const std::vector<std::string>& flags,Budget* budget,bool fullPropagation) {
    if (m.from<0 || m.from>=N || m.to<0 || m.to>=N || m.from==m.to || result<0 || result>3)
        throw std::runtime_error("invalid public move/result");
    int a=board.cells[m.from],d=board.cells[m.to];
    const int id=ownMove?enemy[m.to]:enemy[m.from], ownId=ownToken[m.from];
    if (!a || owner(a)!=(ownMove?0:1) || (d && owner(d)==owner(a)))
        throw std::runtime_error("public move contradicts occupancy");
    if ((result==3)!=(d==0)) throw std::runtime_error("collision result contradicts occupancy");
    if (camp(m.to) && d) throw std::runtime_error("public move attacks occupied camp");
    int deadId=-1,deadSquare=-1;
    if (ownMove) {
        if (!isLegal(board,m,0)) throw std::runtime_error("illegal own move acknowledgement");
        if (d) {
            std::uint16_t allowed=0;
            for (int t=0;t<TYPES;++t) if (combat(type(a),t)==result) allowed|=std::uint16_t(1u<<t);
            restrictDomain(belief,id,allowed);
            if (result==1 || result==2) { deadId=id; deadSquare=m.to; }
        }
    } else {
        restrictDomain(belief,id,std::uint16_t(Belief::kAllTypes&~((1u<<Mine)|(1u<<Flag))));
        Position known=board; known.cells[m.from]=std::int8_t(piece(1,Commander));
        bool ordinary=isLegal(known,m,1);
        known.cells[m.from]=std::int8_t(piece(1,Engineer));
        bool engineer=isLegal(known,m,1);
        if (!ordinary && !engineer) throw std::runtime_error("illegal observed enemy path");
        if (!ordinary) restrictDomain(belief,id,std::uint16_t(1u<<Engineer));
        if (d) {
            std::uint16_t allowed=0;
            for (int t=0;t<TYPES;++t) if (combat(t,type(d))==result) allowed|=std::uint16_t(1u<<t);
            restrictDomain(belief,id,allowed);
        }
        if (result==0 || result==2) { deadId=id; deadSquare=m.from; }
        // Behavior is a very small, bounded soft preference, never an identity
        // exclusion. Only actually observed moves can call this update.
        ++enemyMoveCount[id];
        const double activity=std::min(0.16,0.02*double(enemyMoveCount[id]));
        for (int t=0;t<TYPES;++t)
            belief.weight[id][t]=t==Engineer?1.0+activity:t==Bomb?1.0-activity/2:1.0;
    }
    board.cells[m.from]=0; enemy[m.from]=-1; ownToken[m.from]=-1;
    if (result==1 || result==3) {
        board.cells[m.to]=std::int8_t(a); enemy[m.to]=ownMove?-1:id;
        ownToken[m.to]=ownMove?ownId:-1;
    } else if (result==2) {
        board.cells[m.to]=0; enemy[m.to]=-1; ownToken[m.to]=-1;
    }
    recordQuiet(board,ownMove?0:1,result!=3);
    board.turn=ownMove?1:0; ++plies;
    applyReveal(flags,deadId,deadSquare,budget);
    if (!(fullPropagation?belief.propagate(budget):belief.feasible(budget)))
        throw std::runtime_error("public evidence has no consistent army");
    remember();
}
void Observer::reveal(const std::vector<std::string>& fields,int deadId,Budget* budget) {
    tick(budget); Observer next=*this;
    next.applyReveal(fields,deadId,-1,budget);
    if (!next.belief.propagate(budget)) throw std::runtime_error("flag evidence contradicts inventory");
    *this=std::move(next);
}
void Observer::applyReveal(const std::vector<std::string>& fields,int deadId,int deadSquare,Budget* budget) {
    tick(budget); int revealed=-1; bool unknown=false;
    for (const auto& field:fields) {
        if (field=="00") { unknown=true; continue; }
        int s=square(field);
        if (s<0) throw std::runtime_error("invalid public flag coordinate");
        if (revealed>=0 && revealed!=s) throw std::runtime_error("conflicting public flag coordinates");
        revealed=s;
    }
    if (revealed>=0 && unknown) throw std::runtime_error("conflicting public flag status");
    std::array<bool,25> alive{};
    for (int id:enemy) if (id>=0) alive[id]=true;
    if (revealed>=0) {
        if (revealed!=1 && revealed!=3) throw std::runtime_error("enemy flag outside enemy HQ");
        if (flagSquare>=0 && flagSquare!=revealed) throw std::runtime_error("enemy flag changed position");
        if (flagSquare<0 && commanderKnownAlive_ && deadId>=0)
            restrictDomain(belief,deadId,std::uint16_t(1u<<Commander));
        int flagId=enemy[revealed];
        if (flagId<0 && deadSquare==revealed) flagId=deadId;
        if (flagId<0 && flagSquare<0)
            throw std::runtime_error("public flag has no corresponding enemy token");
        flagSquare=revealed;
        if (flagId>=0) restrictDomain(belief,flagId,std::uint16_t(1u<<Flag));
        // Public revelation also proves the commander is no longer alive.
        for (int id=0;id<25;++id) if (alive[id])
            restrictDomain(belief,id,std::uint16_t(Belief::kAllTypes&~(1u<<Commander)));
        commanderKnownAlive_=false;
    } else if (unknown) {
        if (flagSquare>=0) throw std::runtime_error("public flag revelation cannot be undone");
        for (int id=0;id<25;++id) if (!alive[id])
            restrictDomain(belief,id,std::uint16_t(Belief::kAllTypes&~(1u<<Commander)));
        commanderKnownAlive_=true;
    } else if (deadId>=0 && (belief.domain[deadId]&(1u<<Commander))) {
        // Missing optional evidence is not evidence that a commander survived.
        commanderKnownAlive_=false;
    }
}
std::vector<Position> Observer::worlds(int count,std::mt19937_64& rng,Budget* budget) const {
    if (count<0) throw std::runtime_error("negative world count");
    std::vector<int> flags;
    for (int s:{1,3}) if (enemy[s]>=0 && (belief.domain[enemy[s]]&(1u<<Flag))) {
        Belief probe=belief;
        if (probe.constrain(enemy[s],std::uint16_t(1u<<Flag),budget)) flags.push_back(enemy[s]);
    }
    std::shuffle(flags.begin(),flags.end(),rng);
    std::vector<Position> out; out.reserve(std::size_t(count));
    for (int i=0;i<count;++i) {
        tick(budget); Belief b=belief;
        // Balanced flag-HQ strata improve tactical coverage; this is deliberately
        // not claimed to be an unbiased posterior distribution.
        if (!flags.empty() && !b.constrain(flags[std::size_t(i)%flags.size()],std::uint16_t(1u<<Flag),budget))
            throw std::runtime_error("infeasible flag stratum");
        std::array<int,25> identities{};
        if (!b.sample(rng,identities,budget)) throw std::runtime_error("infeasible world sample");
        Position p=board;
        for (int s=0;s<N;++s) if (enemy[s]>=0) p.cells[s]=std::int8_t(piece(1,identities[enemy[s]]));
        out.push_back(p);
    }
    return out;
}
}
