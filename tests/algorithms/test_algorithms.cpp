#include <ankerl/unordered_dense.h>
#include <flatbush.h>
#include <widetree/algorithms/sorted_delta.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <random>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace {

void require(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

void test_dense() {
    using Key = std::uint64_t;
    ankerl::unordered_dense::map<Key, Key> index;
    std::unordered_map<Key, Key> oracle;
    std::mt19937_64 rng(0x707);
    require(!index.contains(0), "empty map incorrectly reports a hit");
    for (Key i = 0; i < 50000; ++i) {
        const Key key = rng() % 30000;
        if (i % 5 == 0) {
            require(index.erase(key) == oracle.erase(key), "erase parity");
        } else {
            index.insert_or_assign(key, i);
            oracle.insert_or_assign(key, i);
        }
    }
    for (Key key = 0; key < 31000; ++key) {
        const auto a = index.find(key);
        const auto b = oracle.find(key);
        require((a == index.end()) == (b == oracle.end()), "lookup hit/miss parity");
        if (b != oracle.end()) {
            require(a->second == b->second, "lookup value parity");
        }
    }
    require(index.size() == oracle.size(), "map size parity");
    for (const auto& [key, value] : index) {
        require(oracle.at(key) == value, "map iteration parity");
    }
}

void test_flatbush() {
    using B = flatbush::Box<double>;
    std::vector<B> boxes{{0, 0, 1, 1}, {1, 1, 1, 1}, {0, 0, 1, 1}};
    std::mt19937_64 rng(0x496);
    auto sample_box = [&]() -> B {
        const double x = static_cast<double>(rng() % 501) - 250;
        const double y = static_cast<double>(rng() % 501) - 250;
        return {x, y, x + static_cast<double>(rng() % 16), y + static_cast<double>(rng() % 16)};
    };
    for (int i = 0; i < 4096; ++i) {
        boxes.push_back(sample_box());
    }

    flatbush::FlatbushBuilder<double> builder(boxes.size());
    for (const auto& box : boxes) {
        builder.add(box);
    }
    const auto index = builder.finish();
    require(index.numItems() == boxes.size(), "spatial index count");
    auto match_query = [&](B query) {
        std::vector<std::size_t> expected, seen;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            const auto& box = boxes[i];
            if (box.mMinX <= query.mMaxX && box.mMaxX >= query.mMinX &&
                box.mMinY <= query.mMaxY && box.mMaxY >= query.mMinY) {
                expected.push_back(i);
            }
        }
        const bool completed = index.search([&](std::size_t id, const B&) {
            seen.push_back(id);
            return true;
        }, query);
        require(completed && seen == index.search(query), "visitor order and full completion");
        require(index.collides(query) == !expected.empty(), "collision parity");
        std::sort(seen.begin(), seen.end());
        require(seen == expected, "spatial query ID parity");
    };
    match_query({1, 1, 1, 1});
    match_query({1000, 1000, 1100, 1100});
    match_query({-1000, -1000, 1000, 1000});
    for (int i = 0; i < 512; ++i) {
        match_query(sample_box());
    }
    int seen = 0;
    const bool completed = index.search([&](std::size_t, const B&) {
        ++seen;
        return false;
    }, B{1, 1, 1, 1});
    require(!completed && seen == 1, "visitor cancellation");
}

using widetree::algorithms::SortedSplice;
using widetree::algorithms::sorted_splices;

template<class Less>
void replay_splices(std::span<const int> before, std::span<const int> after, Less less) {
    std::vector<int> output;
    std::size_t left = 0, right = 0;
    sorted_splices(before, after, [&](SortedSplice s) {
        require(s.before_offset >= left && s.after_offset >= right, "non-monotone splice");
        require(s.before_offset + s.before_count <= before.size() &&
                s.after_offset + s.after_count <= after.size(), "splice range");
        require(s.before_count || s.after_count, "empty splice");
        require(s.before_offset - left == s.after_offset - right, "unmatched retained run");
        auto retained = before.subspan(left, s.before_offset - left);
        auto added = after.subspan(s.after_offset, s.after_count);
        output.insert(output.end(), retained.begin(), retained.end());
        output.insert(output.end(), added.begin(), added.end());
        left = s.before_offset + s.before_count;
        right = s.after_offset + s.after_count;
    }, less);
    const auto tail = before.subspan(left);
    output.insert(output.end(), tail.begin(), tail.end());
    require(std::equal(output.begin(), output.end(), after.begin(), after.end()), "splice replay");
}

void test_sorted_delta() {
    std::array<std::vector<int>, 256> subsets;
    for (std::size_t m = 0; m < subsets.size(); ++m) {
        for (int i = 0; i < 8; ++i) {
            if ((m & (1u << i)) != 0u) {
                subsets[m].push_back(i);
            }
        }
    }
    for (const auto& before : subsets) {
        for (const auto& after : subsets) {
            replay_splices(before, after, std::less<>{});
        }
    }
    const std::array before{9, 5, 5, 2};
    const std::array after{8, 5, 4, 2, 2};
    replay_splices(before, after, std::greater<>{});

    const std::array old_keys{0, 1, 2, 5, 6}, new_keys{0, 3, 4, 5, 7};
    std::vector<SortedSplice> edits;
    sorted_splices(std::span{old_keys}, std::span{new_keys},
                   [&](SortedSplice s) { edits.push_back(s); });
    require(edits == std::vector<SortedSplice>{{1, 2, 1, 2}, {4, 1, 4, 1}}, "grouped replacements");
    struct Row { int key, value; };
    const std::array old_rows{Row{1, 10}}, new_rows{Row{1, 20}};
    sorted_splices(std::span{old_rows}, std::span{new_rows},
                   [](SortedSplice) { require(false, "reported an equivalent key as a splice"); },
                   [](const Row& a, const Row& b) { return a.key < b.key; });
}

} // namespace

int main() {
    try {
        test_dense();
        test_flatbush();
        test_sorted_delta();
        std::cout << "PASS: dense map, Flatbush (515 queries), sorted splices (65536 subset pairs)\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
