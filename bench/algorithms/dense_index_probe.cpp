// Build: c++ -std=c++20 -O3 -DNDEBUG -I/path/to/unordered_dense/include dense_index_probe.cpp -o probe
// Dependency: martinus/unordered_dense @ 6d8ee70d02c1aed774c0070129ced6e71dfaccbd (MIT).
// Synthetic immutable u64 ID -> u64 value; native default hash/load policy, not a layout-only comparison.
// Timings exclude input generation, parity checks and destruction; no RSS, GUI or end-to-end measurement.
#include <ankerl/unordered_dense.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

using U = std::uint64_t;
using Rows = std::vector<std::pair<U,U>>;
using Clock = std::chrono::steady_clock;
constexpr U seed = 0x234bd913eac5b17dULL, step = 0x9e3779b97f4a7c15ULL;
constexpr int rounds = 3;
U mix(U x) { // SplitMix64 finalizer; bijective on uint64_t.
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
void shuffle_rows(Rows& a, U& rng) {
    for (std::size_t i = a.size(); i > 1; --i)
        std::swap(a[i-1], a[mix(rng += step) % i]);
}
U pair_check(U k, U v) { return k ^ (v * step); }
struct Input {
    Rows rows, queries;  // expected value is zero for a miss; inserted values start at 1.
    U value_sum = 0, pair_sum = 0;
    explicit Input(std::size_t n) {
        rows.reserve(n); queries.reserve(2*n);
        for (U i = 0; i < n; ++i) {
            const U k = mix(seed+i), v = i+1;
            rows.emplace_back(k,v); queries.emplace_back(k,v);
            queries.emplace_back(mix(seed+n+i),0); // disjoint preimage range: guaranteed miss.
            value_sum += v; pair_sum += pair_check(k,v);
        }
        U rng = seed; shuffle_rows(rows,rng); shuffle_rows(queries,rng);
    }
};
template<class C> U get(C const& m, U k) {
    if constexpr (std::is_same_v<C,Rows>) {
        auto it = std::lower_bound(m.begin(),m.end(),k,[](auto const& p,U x){return p.first<x;});
        return it != m.end() && it->first == k ? it->second : 0;
    } else {
        auto it = m.find(k); return it == m.end() ? 0 : it->second;
    }
}
using Sample = std::array<double,3>;
template<class C> Sample run(Input const& in) {
    C m;
    const auto t0 = Clock::now();
    m.reserve(in.rows.size());
    if constexpr (std::is_same_v<C,Rows>) {
        m.assign(in.rows.begin(),in.rows.end());
        std::sort(m.begin(),m.end(),[](auto const& a,auto const& b){return a.first < b.first;});
    } else {
        for (auto const& [k,v]:in.rows) m.emplace(k,v);
    }
    const auto t1 = Clock::now();
    if (m.size() != in.rows.size()) throw std::runtime_error("build cardinality");
    for (auto const& [k,expected]:in.queries) // also standardizes the warm-up before timing
        if (get(m,k) != expected) throw std::runtime_error("lookup mismatch");
    U sum=0, hits=0, pairs=0;
    const auto t2 = Clock::now();
    for (auto const& q:in.queries) { U v=get(m,q.first); sum+=v; hits+=(v!=0); }
    const auto t3 = Clock::now();
    for (auto const& [k,v]:m) pairs+=pair_check(k,v); // independent of iteration order
    const auto t4 = Clock::now();
    if (hits!=in.rows.size() || sum!=in.value_sum || pairs!=in.pair_sum)
        throw std::runtime_error("timed pass checksum");
    auto ns=[](auto a,auto b){return std::chrono::duration<double,std::nano>(b-a).count();};
    return {ns(t0,t1)/1e6, ns(t2,t3)/in.queries.size(), ns(t3,t4)/in.rows.size()};
}
int main() {
    using Dense = ankerl::unordered_dense::map<U,U>;
    using Std = std::unordered_map<U,U>;
    constexpr std::array<const char*,3> names={"std::unordered_map","unordered_dense","sorted_vector"};
    constexpr std::array<Sample(*)(Input const&),3> tests={run<Std>,run<Dense>,run<Rows>};
    std::cout << std::fixed << std::setprecision(2);
    for (std::size_t n : {100000u,1000000u}) {
        Input in(n);
        std::array<std::array<Sample,rounds>,3> results{};
        for (int r=0;r<rounds;++r) for (int i=0;i<3;++i) {
            int id=(r+i)%3; results[id][r]=tests[id](in);
        }
        std::cout << "n="<<n<<" hits="<<n<<" misses="<<n<<" value_sum="<<in.value_sum
                  <<" pair_sum="<<in.pair_sum<<" exact_parity=PASS\n";
        std::cout<<"method median_build_ms median_lookup_ns/query median_iter_ns/item\n";
        for (int id=0;id<3;++id) {
            std::cout<<names[id];
            for (int d=0;d<3;++d) {
                std::array<double,rounds> v{};
                for(int r=0;r<rounds;++r) v[r]=results[id][r][d];
                std::sort(v.begin(),v.end()); std::cout<<" "<<v[rounds/2];
            }
            std::cout<<"\n";
        }
    }
}
