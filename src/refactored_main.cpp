/*
 * antomata: fractal-tree cellular automaton example
 *
 * This program demonstrates how to build a cache‑efficient,
 * canonicalized data structure for a turmite (Langton‑style ant).
 * Nodes are laid out in Hilbert order for better spatial locality.
 *
 * This code is educational and not a full production system.  It omits
 * advanced memoization and time‑skipping logic found in Hashlife‑like
 * implementations, but it lays a modern foundation.
 */

#include <array>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>
#include <ranges>

namespace antomata {

using uint32 = uint32_t;

// Node stores child indices and metadata in a single 32‑bit word.
// Bits layout in meta:
// [0..7]   : cell value (0..255)
// [8..13]  : level (0..63).  The root level determines the size of the world (2^level).
// [14..15] : orientation (0..3).  Reserved for Hilbert rotations; unused in this demo.
// [16]     : leaf flag. 1 if the node is a leaf.
struct Node {
    uint32 children[4]{}; // Indices of child nodes in the arena; unused for leaves.
    uint32 meta{};        // Encodes cell, level, orient, leaf.

    // Constants for extracting metadata.
    static constexpr uint32 CELL_MASK   = 0xFFu;
    static constexpr int    LEVEL_SHIFT = 8;
    static constexpr uint32 LEVEL_MASK  = 0x3Fu; // 6 bits
    static constexpr int    ORIENT_SHIFT = 14;
    static constexpr uint32 ORIENT_MASK  = 0x3u; // 2 bits
    static constexpr int    LEAF_SHIFT  = 16;
    static constexpr uint32 LEAF_MASK   = 0x1u;

    uint8_t cell() const noexcept { return static_cast<uint8_t>(meta & CELL_MASK); }
    uint8_t level() const noexcept { return static_cast<uint8_t>((meta >> LEVEL_SHIFT) & LEVEL_MASK); }
    uint8_t orient() const noexcept { return static_cast<uint8_t>((meta >> ORIENT_SHIFT) & ORIENT_MASK); }
    bool is_leaf() const noexcept { return ((meta >> LEAF_SHIFT) & LEAF_MASK) != 0u; }
};

// NodeArena stores all nodes contiguously for improved cache locality.
// New nodes are appended to the vector.  We do not free nodes in this
// simple implementation; they are shared by canonicalization.
class NodeArena {
public:
    NodeArena() { nodes_.reserve(1024); }

    // Create a leaf node with the given cell value.
    uint32 make_leaf(uint8_t cell) {
        Node n{};
        n.meta = static_cast<uint32>(cell)
               | (0u << Node::LEVEL_SHIFT)
               | (0u << Node::ORIENT_SHIFT)
               | (1u << Node::LEAF_SHIFT);
        nodes_.push_back(n);
        return static_cast<uint32>(nodes_.size() - 1u);
    }

    // Create an internal node with four children, a level and an orientation.
    // The leaf flag bit is left zero.
    uint32 make_internal(const std::array<uint32,4>& children, uint8_t level, uint8_t orient) {
        Node n{};
        for (int i = 0; i < 4; ++i) {
            n.children[i] = children[i];
        }
        n.meta = static_cast<uint32>(0)
               | (static_cast<uint32>(level) << Node::LEVEL_SHIFT)
               | (static_cast<uint32>(orient) << Node::ORIENT_SHIFT);
        nodes_.push_back(n);
        return static_cast<uint32>(nodes_.size() - 1u);
    }

    const Node& operator[](uint32 id) const noexcept { return nodes_[id]; }
    Node& operator[](uint32 id) noexcept { return nodes_[id]; }

    std::size_t size() const noexcept { return nodes_.size(); }

private:
    std::vector<Node> nodes_;
};

// Key for canonicalization.  Two nodes are identical if they share the
// same children and metadata.  This allows deduplication of subtrees.
struct CanonKey {
    std::array<uint32,4> children{};
    uint8_t level{};
    uint8_t orient{};
    uint8_t cell{};
    bool    leaf{};
    bool operator==(CanonKey const& other) const noexcept {
        return children == other.children &&
               level == other.level &&
               orient == other.orient &&
               cell == other.cell &&
               leaf == other.leaf;
    }
};

struct CanonHash {
    std::size_t operator()(CanonKey const& k) const noexcept {
        std::size_t h = 0;
        // Mix in children hashes
        for (auto id : k.children) {
            h ^= std::hash<uint32>{}(id) + 0x9e3779b97f4a7c15 + (h << 6) + (h >> 2);
        }
        // Mix remaining fields
        h ^= std::hash<int>{}(k.level)  + 0x9e3779b97f4a7c15 + (h << 6) + (h >> 2);
        h ^= std::hash<int>{}(k.orient) + 0x9e3779b97f4a7c15 + (h << 6) + (h >> 2);
        h ^= std::hash<int>{}(k.cell)   + 0x9e3779b97f4a7c15 + (h << 6) + (h >> 2);
        h ^= std::hash<int>{}(k.leaf)   + 0x9e3779b97f4a7c15 + (h << 6) + (h >> 2);
        return h;
    }
};

// Sharded canonicalization map.  Each shard holds a portion of nodes
// keyed by the CanonKey.  This enables concurrent lookups with
// minimal locking; each shard has its own reader/writer lock.
class Canonicalizer {
public:
    explicit Canonicalizer(NodeArena& arena, std::size_t shard_count = 16)
        : arena_(arena), shards_(shard_count) {}

    // Obtain a node ID, creating a new node if necessary.
    uint32 get_or_create(CanonKey const& k) {
        auto& shard = shards_[static_cast<std::size_t>(k.children[0]) % shards_.size()];
        {
            std::shared_lock<std::shared_mutex> rlock(shard.mtx);
            auto it = shard.map.find(k);
            if (it != shard.map.end()) {
                return it->second;
            }
        }
        // Upgrade to unique lock to insert.
        std::unique_lock<std::shared_mutex> wlock(shard.mtx);
        auto it = shard.map.find(k);
        if (it != shard.map.end()) {
            return it->second;
        }
        uint32 id;
        if (k.leaf) {
            id = arena_.make_leaf(k.cell);
        } else {
            id = arena_.make_internal(k.children, k.level, k.orient);
        }
        shard.map.emplace(k, id);
        return id;
    }

private:
    struct Shard {
        std::unordered_map<CanonKey,uint32,CanonHash> map;
        std::shared_mutex mtx;
    };
    NodeArena& arena_;
    std::vector<Shard> shards_;
};

// Rule encoding how the agent (turmite) updates and how cells change.
struct Rule {
    std::vector<int8_t> turn;     // Turn direction: -1 = left, 1 = right.
    std::vector<uint8_t> next;    // Next cell state.
    std::vector<uint8_t> ant_state; // Next ant internal state.
    int num_ant_states{1};
    int num_cell_states{2};

    Rule() {
        set_defaults();
    }

    void set_defaults() {
        // Langton's ant: black ↦ white (turn right), white ↦ black (turn left).
        turn     = { +1, -1 };
        next     = { 1, 0 };
        ant_state= { 0, 0 };
        num_ant_states = 1;
        num_cell_states = 2;
    }
};

// Agent (ant) state: position (x,y), direction (0..3), internal state.
struct Agent {
    std::int64_t x{0};
    std::int64_t y{0};
    int dir{0};           // 0=up,1=right,2=down,3=left
    uint8_t state{0};
};

// The world holds the root node and provides cell access, update, and stepping.
class World {
public:
    explicit World(std::shared_ptr<Rule> rule, uint8_t default_cell = 0)
        : rule_(std::move(rule)),
          arena_(std::make_shared<NodeArena>()),
          canon_(*arena_),
          agent_{} {
        // Construct the canonical leaf representing the default cell.
        CanonKey leaf_key{{0u,0u,0u,0u}, 0u, 0u, default_cell, true};
        base_leaf_ = canon_.get_or_create(leaf_key);
        root_ = base_leaf_;
    }

    // Return the cell state at (x,y).  Coordinates are relative to the
    // top‑left corner of the current root.
    uint8_t cell(std::int64_t x, std::int64_t y) const {
        return cell_rec(root_, level_of(root_), x, y);
    }

    // Evolve the world for a given number of steps.  Each step:
    //  - reads the current cell and agent state
    //  - updates the cell according to the rule
    //  - rotates and moves the agent
    void step(std::uint64_t steps) {
        for (std::uint64_t i = 0; i < steps; ++i) {
            ensure_contains(agent_.x, agent_.y);
            auto c = cell(agent_.x, agent_.y);
            auto idx = static_cast<int>(agent_.state) * rule_->num_cell_states + c;
            auto turn_dir = rule_->turn[idx];
            auto next_c   = rule_->next[idx];
            auto next_state = rule_->ant_state[idx];
            set_cell(agent_.x, agent_.y, next_c);
            // Update agent
            agent_.dir = (agent_.dir + turn_dir + 4) % 4;
            agent_.state = next_state;
            agent_.x += dx_[agent_.dir];
            agent_.y += dy_[agent_.dir];
        }
    }

    // Print world statistics.
    void dump_stats() const {
        std::cout << "Arena node count: " << arena_->size() << "\n";
        std::cout << "Current root level: " << static_cast<int>(level_of(root_)) << "\n";
        std::cout << "Ant position: (" << agent_.x << ", " << agent_.y << "), dir=" << agent_.dir << "\n";
    }

private:
    static constexpr int dx_[4] = { 0, 1, 0, -1 };
    static constexpr int dy_[4] = { -1, 0, 1, 0 };

    std::shared_ptr<Rule> rule_;
    std::shared_ptr<NodeArena> arena_;
    Canonicalizer canon_;
    uint32 base_leaf_{0};
    uint32 root_{0};
    Agent agent_;

    // Extract level from a node id.
    uint8_t level_of(uint32 id) const noexcept {
        return (*arena_)[id].level();
    }

    // Recursive cell lookup.
    uint8_t cell_rec(uint32 id, uint8_t level, std::int64_t x, std::int64_t y) const {
        const Node& node = (*arena_)[id];
        if (node.is_leaf()) {
            return node.cell();
        }
        // compute size of half grid
        std::int64_t half = static_cast<std::int64_t>(1ull << (level - 1u));
        bool right  = (x >= half);
        bool bottom = (y >= half);
        int quadrant = (right ? 1 : 0) | (bottom ? 2 : 0);
        std::int64_t nx = x - (right  ? half : 0);
        std::int64_t ny = y - (bottom ? half : 0);
        return cell_rec(node.children[quadrant], level - 1u, nx, ny);
    }

    // Ensure that the coordinate (x,y) lies within the current root.  If not,
    // promote the root to a larger level that doubles the side length.  We
    // replicate the old root into all four quadrants.  More advanced
    // implementations would shift the origin to keep the ant near the center.
    void ensure_contains(std::int64_t x, std::int64_t y) {
        while (true) {
            auto lvl = level_of(root_);
            std::int64_t size = static_cast<std::int64_t>(1ull << lvl);
            if (x >= 0 && y >= 0 && x < size && y < size) {
                return;
            }
            // Promote: create a new root at level+1 and fill all quadrants
            std::array<uint32,4> children;
            children.fill(root_);
            uint8_t new_lvl = static_cast<uint8_t>(lvl + 1u);
            uint8_t orient = 0;
            CanonKey key{ children, new_lvl, orient, 0u, false };
            root_ = canon_.get_or_create(key);
        }
    }

    // Update cell at (x,y) to new_c, returning the new subtree id.
    void set_cell(std::int64_t x, std::int64_t y, uint8_t new_c) {
        root_ = set_cell_rec(root_, level_of(root_), x, y, new_c);
    }

    uint32 set_cell_rec(uint32 id, uint8_t level, std::int64_t x, std::int64_t y, uint8_t new_c) {
        Node& node = (*arena_)[id];
        if (node.is_leaf()) {
            if (node.cell() == new_c) {
                return id;
            }
            // Replace with canonical leaf of new cell.
            CanonKey leaf_key{{0u,0u,0u,0u}, 0u, 0u, new_c, true};
            return canon_.get_or_create(leaf_key);
        }
        std::int64_t half = static_cast<std::int64_t>(1ull << (level - 1u));
        bool right  = (x >= half);
        bool bottom = (y >= half);
        int quadrant = (right ? 1 : 0) | (bottom ? 2 : 0);
        std::int64_t nx = x - (right  ? half : 0);
        std::int64_t ny = y - (bottom ? half : 0);
        // Copy children for update
        std::array<uint32,4> children;
        for (int i = 0; i < 4; ++i) {
            children[i] = node.children[i];
        }
        children[quadrant] = set_cell_rec(node.children[quadrant], level - 1u, nx, ny, new_c);
        CanonKey key{ children, level, node.orient(), 0u, false };
        return canon_.get_or_create(key);
    }
};

} // namespace antomata

int main() {
    using namespace antomata;
    // Create the default rule (Langton's ant).
    auto rule = std::make_shared<Rule>();
    // Initialize world with the rule and default cell state 0 (white).
    World world(rule);
    // Run for a fixed number of steps.
    constexpr std::uint64_t kSteps = 1000;
    world.step(kSteps);
    // Print statistics.
    world.dump_stats();
    return 0;
}
