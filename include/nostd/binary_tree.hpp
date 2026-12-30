#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/checked.hpp>
#include <nostd/hash.hpp>
#include <nostd/detail/slice_type.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>

namespace nostd {

// Unbalanced binary search tree of unique values. Slot 0 is reserved, so a node
// handle of 0 means "none". Ordering uses `less`, or `<` when it is omitted.
// The same `less` has to be used for every call on one tree. format_one, hash,
// and operator== walk in order, so shape does not matter. min and max are the
// in-order ends of that order.
template <Is_Trivial_Value T>
struct Binary_Tree_Node {
    T value    = {};
    u32 left   = 0;
    u32 right  = 0;
    u32 parent = 0;
};

template <Is_Trivial_Value T>
struct Binary_Tree {
    Array<Binary_Tree_Node<T>> nodes;
    usize size    = 0;
    u32 root      = 0;
    u32 free_head = 0;
};

struct Binary_Tree_Insert {
    u32 node      = 0;
    bool inserted = false;
};

template <Is_Trivial_Value T>
struct Binary_Tree_Iterator {
    const Binary_Tree<T> *tree = nullptr;
    u32 index                  = 0;
};

namespace detail {

struct Tree_Less_Than {
    template <typename T>
    [[nodiscard]] constexpr bool operator()(const T &left, const T &right) const noexcept {
        return left < right;
    }
};

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 acquire_tree_node(Binary_Tree<T> *tree) noexcept {
    if (tree->free_head != 0) {
        const u32 index = tree->free_head;
        tree->free_head = tree->nodes.data[index].left;
        tree->nodes.data[index].left   = 0;
        tree->nodes.data[index].right  = 0;
        tree->nodes.data[index].parent = 0;
        return index;
    }

    if (tree->nodes.size == 0) {
        Binary_Tree_Node<T> sentinel;
        append(&tree->nodes, sentinel);
    }
    if (tree->nodes.size > U32_MAX) [[unlikely]] {
        NOSTD_ASSERT(false, "Binary tree node index exceeds u32 (size: %)!", tree->nodes.size);
        NOSTD_PANIC("Binary tree node index exceeds u32!");
    }

    Binary_Tree_Node<T> node;
    append(&tree->nodes, node);
    return static_cast<u32>(tree->nodes.size - 1);
}

template <Is_Trivial_Value T>
constexpr void release_tree_node(Binary_Tree<T> *tree, u32 node) noexcept {
    Binary_Tree_Node<T> *nodes = tree->nodes.data;
    nodes[node].left   = tree->free_head;
    nodes[node].right  = 0;
    nodes[node].parent = 0;
    tree->free_head = node;
    tree->size -= 1;
}

template <Is_Trivial_Value T>
constexpr void transplant(Binary_Tree<T> *tree, u32 from, u32 to) noexcept {
    Binary_Tree_Node<T> *nodes = tree->nodes.data;
    const u32 parent = nodes[from].parent;
    if (parent == 0)                     tree->root = to;
    else if (nodes[parent].left == from) nodes[parent].left = to;
    else                                 nodes[parent].right = to;
    if (to != 0) nodes[to].parent = parent;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_leftmost(const Binary_Tree<T> &tree, u32 node) noexcept {
    usize steps = 0;
    while (node != 0 && tree.nodes.data[node].left != 0) {
        node = tree.nodes.data[node].left;
        steps += 1;
        if (steps > tree.nodes.size) return node;
    }
    return node;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_rightmost(const Binary_Tree<T> &tree, u32 node) noexcept {
    usize steps = 0;
    while (node != 0 && tree.nodes.data[node].right != 0) {
        node = tree.nodes.data[node].right;
        steps += 1;
        if (steps > tree.nodes.size) return node;
    }
    return node;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_successor(const Binary_Tree<T> &tree, u32 node) noexcept {
    const Binary_Tree_Node<T> *nodes = tree.nodes.data;
    if (nodes[node].right != 0) return get_leftmost(tree, nodes[node].right);

    u32 current = node;
    u32 parent = nodes[current].parent;
    usize steps = 0;
    while (parent != 0 && nodes[parent].right == current) {
        current = parent;
        parent = nodes[current].parent;
        steps += 1;
        if (steps > tree.nodes.size) return 0;
    }
    return parent;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_predecessor(const Binary_Tree<T> &tree, u32 node) noexcept {
    const Binary_Tree_Node<T> *nodes = tree.nodes.data;
    if (nodes[node].left != 0) return get_rightmost(tree, nodes[node].left);

    u32 current = node;
    u32 parent = nodes[current].parent;
    usize steps = 0;
    while (parent != 0 && nodes[parent].left == current) {
        current = parent;
        parent = nodes[current].parent;
        steps += 1;
        if (steps > tree.nodes.size) return 0;
    }
    return parent;
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr u32 find_tree_node(const Binary_Tree<T> &tree, const T &value, const Less &less) noexcept {
    u32 current = tree.root;
    while (current != 0) {
        const T &current_value = tree.nodes.data[current].value;
        if (less(value, current_value))      current = tree.nodes.data[current].left;
        else if (less(current_value, value)) current = tree.nodes.data[current].right;
        else                                 return current;
    }
    return 0;
}

} // namespace detail

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_live_tree_node(const Binary_Tree<T> &tree, u32 node) noexcept;

template <Is_Trivial_Value T>
constexpr void init(Binary_Tree<T> *tree, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    if (capacity > U32_MAX) [[unlikely]] {
        NOSTD_ASSERT(false, "Binary tree capacity (%) exceeds u32!", capacity);
        NOSTD_PANIC("Binary tree capacity exceeds u32!");
    }

    usize slots = 0;
    if (capacity > 0 && !try_add(&slots, capacity, usize{1})) [[unlikely]] {
        NOSTD_PANIC("Binary tree capacity exceeds u32!");
    }
    init(&tree->nodes, slots, allocator);
    tree->size      = 0;
    tree->root      = 0;
    tree->free_head = 0;
}

template <Is_Trivial_Value T>
constexpr void init_with_allocator(Binary_Tree<T> *tree, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    init(tree, 0, allocator);
}

template <Is_Trivial_Value T>
constexpr void destroy(Binary_Tree<T> *tree) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    destroy(&tree->nodes);
    tree->size      = 0;
    tree->root      = 0;
    tree->free_head = 0;
}

template <Is_Trivial_Value T>
constexpr void clear(Binary_Tree<T> *tree) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    clear(&tree->nodes);
    tree->size      = 0;
    tree->root      = 0;
    tree->free_head = 0;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Binary_Tree<T> *tree, usize capacity) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    if (capacity == 0) return true;

    usize slots = 0;
    return capacity <= U32_MAX && try_add(&slots, capacity, usize{1}) && try_reserve(&tree->nodes, slots);
}

template <Is_Trivial_Value T>
constexpr void reserve(Binary_Tree<T> *tree, usize capacity) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    if (try_reserve(tree, capacity)) [[likely]] {
        return;
    }
    if (capacity > U32_MAX || capacity == USIZE_MAX) [[unlikely]] {
        NOSTD_ASSERT(false, "Binary tree capacity (%) exceeds u32!", capacity);
        NOSTD_PANIC("Binary tree capacity exceeds u32!");
    }
    NOSTD_PANIC("Binary tree allocation failed!");
}

// Drops spare slot storage. Live and free indices stay valid.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_shrink_to_fit(Binary_Tree<T> *tree) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    return try_shrink_to_fit(&tree->nodes);
}

template <Is_Trivial_Value T>
constexpr void shrink_to_fit(Binary_Tree<T> *tree) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    shrink_to_fit(&tree->nodes);
}

template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void fill(Binary_Tree<T> *tree, const T &value, const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    if (tree->size == 0) return;

    // A search tree cannot retain duplicate copies of the filled value.
    clear(tree);
    if (!insert(tree, value, less).inserted) [[unlikely]] {
        NOSTD_PANIC("Binary tree fill failed!");
    }
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
constexpr Binary_Tree_Insert insert(Binary_Tree<T> *tree, const T &value, const Less &less) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    const T saved = value;
    if (tree->root == 0) {
        const u32 index = detail::acquire_tree_node(tree);
        Binary_Tree_Node<T> *nodes = tree->nodes.data;
        nodes[index].value  = saved;
        nodes[index].left   = 0;
        nodes[index].right  = 0;
        nodes[index].parent = 0;
        tree->root = index;
        tree->size += 1;
        return {
            .node = index,
            .inserted = true
        };
    }

    u32 parent = 0;
    u32 current = tree->root;
    bool left_side = false;
    while (current != 0) {
        parent = current;
        const T &current_value = tree->nodes.data[current].value;
        if (less(saved, current_value)) {
            left_side = true;
            current = tree->nodes.data[current].left;
        } else if (less(current_value, saved)) {
            left_side = false;
            current = tree->nodes.data[current].right;
        } else {
            return {
                .node = current,
                .inserted = false
            };
        }
    }

    const u32 index = detail::acquire_tree_node(tree);
    Binary_Tree_Node<T> *nodes = tree->nodes.data;
    nodes[index].value  = saved;
    nodes[index].left   = 0;
    nodes[index].right  = 0;
    nodes[index].parent = parent;
    if (left_side) nodes[parent].left = index;
    else           nodes[parent].right = index;
    tree->size += 1;
    return {
        .node = index,
        .inserted = true
    };
}

template <Is_Trivial_Value T>
constexpr Binary_Tree_Insert insert(Binary_Tree<T> *tree, const T &value) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    return insert(tree, value, detail::Tree_Less_Than{});
}

template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr usize insert(
        Binary_Tree<T> *tree,
        Slice<const Identity<T>> values,
        const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    usize inserted = 0;
    for (const T &value : values) {
        if (insert(tree, value, less).inserted) inserted += 1;
    }
    return inserted;
}

// Use only existing slots. A duplicate still reports its node when the tree is full.
template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr Binary_Tree_Insert try_insert(Binary_Tree<T> *tree, const T &value, const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    const auto &nodes = tree->nodes;
    if (tree->free_head == 0 && (nodes.capacity < 2 || nodes.size >= nodes.capacity || nodes.size > U32_MAX)) {
        return {.node = detail::find_tree_node(*tree, value, less)};
    }
    return insert(tree, value, less);
}

// Count new nodes. try_insert stops when no free or reserved slot remains.
template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr usize try_insert(
        Binary_Tree<T> *tree,
        Slice<const Identity<T>> values,
        const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    usize inserted = 0;
    for (const T &value : values) {
        const auto result = try_insert(tree, value, less);
        if (result.node == 0) break;
        if (result.inserted) inserted += 1;
    }
    return inserted;
}

template <Is_Trivial_Value T>
constexpr bool try_remove_node(Binary_Tree<T> *tree, u32 node) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    if (!is_live_tree_node(*tree, node)) return false;

    Binary_Tree_Node<T> *nodes = tree->nodes.data;
    const u32 left  = nodes[node].left;
    const u32 right = nodes[node].right;
    if (left == 0) {
        detail::transplant(tree, node, right);
    } else if (right == 0) {
        detail::transplant(tree, node, left);
    } else {
        u32 get_successor = right;
        while (nodes[get_successor].left != 0) {
            get_successor = nodes[get_successor].left;
        }
        if (nodes[get_successor].parent != node) {
            detail::transplant(tree, get_successor, nodes[get_successor].right);
            nodes = tree->nodes.data;
            nodes[get_successor].right = nodes[node].right;
            nodes[nodes[get_successor].right].parent = get_successor;
        }
        detail::transplant(tree, node, get_successor);
        nodes = tree->nodes.data;
        nodes[get_successor].left = left;
        nodes[left].parent = get_successor;
    }
    detail::release_tree_node(tree, node);
    return true;
}

template <Is_Trivial_Value T>
constexpr usize try_remove_nodes(
        Binary_Tree<T> *tree,
        Slice<const u32> nodes) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    usize removed = 0;
    for (const u32 node : nodes) {
        if (try_remove_node(tree, node)) removed += 1;
    }
    return removed;
}

template <Is_Trivial_Value T>
constexpr void remove_node(Binary_Tree<T> *tree, u32 node) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    if (!try_remove_node(tree, node)) [[unlikely]] {
        NOSTD_ASSERT(false, "Binary tree node (%) is not in the tree!", node);
        NOSTD_PANIC("Binary tree node is not in the tree!");
    }
}

template <Is_Trivial_Value T>
constexpr void remove_nodes(
        Binary_Tree<T> *tree,
        Slice<const u32> nodes) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    for (const u32 node : nodes) {
        remove_node(tree, node);
    }
}

template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr bool try_remove(Binary_Tree<T> *tree, const T &value, const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    return try_remove_node(tree, detail::find_tree_node(*tree, value, less));
}

template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr usize try_remove(
        Binary_Tree<T> *tree,
        Slice<const Identity<T>> values,
        const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);

    usize removed = 0;
    for (const T &value : values) {
        if (try_remove(tree, value, less)) removed += 1;
    }
    return removed;
}

template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void remove(Binary_Tree<T> *tree, const T &value, const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    if (!try_remove(tree, value, less)) [[unlikely]] {
        NOSTD_ASSERT(false, "Binary tree does not contain the value!");
        NOSTD_PANIC("Binary tree does not contain the value!");
    }
}

template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
constexpr void remove(
        Binary_Tree<T> *tree,
        Slice<const Identity<T>> values,
        const Less &less = {}) noexcept {
    NOSTD_ASSERT(tree != nullptr);
    for (const T &value : values) {
        remove(tree, value, less);
    }
}

template <Is_Trivial_Value T>
constexpr auto operator++(Binary_Tree_Iterator<T> &iterator) noexcept -> Binary_Tree_Iterator<T> & {
    NOSTD_ASSERT(iterator.tree != nullptr && iterator.index != 0);
    iterator.index = detail::get_successor(*iterator.tree, iterator.index);
    return iterator;
}

template <Is_Trivial_Value T>
constexpr auto operator++(Binary_Tree_Iterator<T> &iterator, int) noexcept -> Binary_Tree_Iterator<T> {
    auto previous = iterator;
    ++iterator;
    return previous;
}

template <Is_Trivial_Value T>
constexpr auto operator--(Binary_Tree_Iterator<T> &iterator) noexcept -> Binary_Tree_Iterator<T> & {
    NOSTD_ASSERT(iterator.tree != nullptr);
    iterator.index = iterator.index == 0 ? detail::get_rightmost(*iterator.tree, iterator.tree->root)
                                         : detail::get_predecessor(*iterator.tree, iterator.index);
    NOSTD_ASSERT(iterator.index != 0);
    return iterator;
}

template <Is_Trivial_Value T>
constexpr auto operator--(Binary_Tree_Iterator<T> &iterator, int) noexcept -> Binary_Tree_Iterator<T> {
    auto previous = iterator;
    --iterator;
    return previous;
}

template <Is_Trivial_Value T>
constexpr auto operator+=(
        Binary_Tree_Iterator<T> &iterator,
        ssize offset) noexcept -> Binary_Tree_Iterator<T> & {
    while (offset > 0) {
        ++iterator;
        offset -= 1;
    }
    while (offset < 0) {
        --iterator;
        offset += 1;
    }
    return iterator;
}

template <Is_Trivial_Value T>
constexpr auto operator-=(
        Binary_Tree_Iterator<T> &iterator,
        ssize offset) noexcept -> Binary_Tree_Iterator<T> & {
    while (offset > 0) {
        --iterator;
        offset -= 1;
    }
    while (offset < 0) {
        ++iterator;
        offset += 1;
    }
    return iterator;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto operator+(
        Binary_Tree_Iterator<T> iterator,
        ssize offset) noexcept -> Binary_Tree_Iterator<T> {
    iterator += offset;
    return iterator;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto operator-(
        Binary_Tree_Iterator<T> iterator,
        ssize offset) noexcept -> Binary_Tree_Iterator<T> {
    iterator -= offset;
    return iterator;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &operator*(const Binary_Tree_Iterator<T> &iterator) noexcept {
    NOSTD_ASSERT(iterator.tree != nullptr && iterator.index != 0);
    return iterator.tree->nodes.data[iterator.index].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool operator==(
        const Binary_Tree_Iterator<T> &left,
        const Binary_Tree_Iterator<T> &right) noexcept {
    return left.tree == right.tree && left.index == right.index;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool operator!=(
        const Binary_Tree_Iterator<T> &left,
        const Binary_Tree_Iterator<T> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &min(const Binary_Tree<T> &tree) noexcept {
    const u32 node = get_first(tree);
    if (node == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "min() expects a non-empty range (size: %)!", tree.size);
        NOSTD_PANIC("min() expects a non-empty range!");
    }
    return *get_value(tree, node);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &max(const Binary_Tree<T> &tree) noexcept {
    const u32 node = get_last(tree);
    if (node == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "max() expects a non-empty range (size: %)!", tree.size);
        NOSTD_PANIC("max() expects a non-empty range!");
    }
    return *get_value(tree, node);
}

template <Is_Trivial_Value T, typename Less = detail::Tree_Less_Than>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr usize count(const Binary_Tree<T> &tree, const Identity<T> &value, const Less &less = {}) noexcept {
    return contains(tree, value, less) ? 1 : 0;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr bool operator==(const Binary_Tree<T> &left, const Binary_Tree<U> &right) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "operator==() expects the element types to support ==!");
    if (left.size != right.size) return false;
    if (left.size == 0) return true;

    u32 left_node  = detail::get_leftmost(left, left.root);
    u32 right_node = detail::get_leftmost(right, right.root);
    while (left_node != 0 && right_node != 0) {
        if (!Default_Equal{}(left.nodes.data[left_node].value, right.nodes.data[right_node].value)) return false;
        left_node  = detail::get_successor(left, left_node);
        right_node = detail::get_successor(right, right_node);
    }
    return left_node == 0 && right_node == 0;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr bool operator!=(const Binary_Tree<T> &left, const Binary_Tree<U> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool contains(const Binary_Tree<T> &tree, const T &value, const Less &less) noexcept {
    return detail::find_tree_node(tree, value, less) != 0;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool contains(const Binary_Tree<T> &tree, const T &value) noexcept {
    return contains(tree, value, detail::Tree_Less_Than{});
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_empty(const Binary_Tree<T> &tree) noexcept {
    return tree.size == 0;
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_valid(const Binary_Tree<T> &tree, const Less &less) noexcept {
    if (tree.nodes.size == 0) return tree.size == 0 && tree.root == 0 && tree.free_head == 0;
    if ((tree.root == 0) != (tree.size == 0)) return false;
    if (tree.root != 0 && tree.nodes.data[tree.root].parent != 0) return false;

    usize seen = 0;
    bool have_previous = false;
    T previous = {};
    u32 node = tree.root == 0 ? 0 : detail::get_leftmost(tree, tree.root);
    while (node != 0) {
        seen += 1;
        if (seen > tree.size || node >= tree.nodes.size) return false;

        const Binary_Tree_Node<T> &current = tree.nodes.data[node];
        if (current.left == node || current.right == node) return false;
        if (current.left != 0) {
            if (current.left >= tree.nodes.size || tree.nodes.data[current.left].parent != node) return false;
        }
        if (current.right != 0) {
            if (current.right >= tree.nodes.size || tree.nodes.data[current.right].parent != node) return false;
        }
        if (have_previous && !less(previous, current.value)) return false;
        previous = current.value;
        have_previous = true;
        node = detail::get_successor(tree, node);
    }
    if (seen != tree.size) return false;

    usize free_count = 0;
    u32 free_node    = tree.free_head;
    while (free_node != 0) {
        if (free_node >= tree.nodes.size) return false;
        free_count += 1;
        if (free_count > tree.nodes.size) return false;
        free_node = tree.nodes.data[free_node].left;
    }
    return free_count + tree.size + 1 == tree.nodes.size;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_valid(const Binary_Tree<T> &tree) noexcept {
    return is_valid(tree, detail::Tree_Less_Than{});
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_live_tree_node(const Binary_Tree<T> &tree, u32 node) noexcept {
    if (node == 0 || tree.nodes.data == nullptr || node >= tree.nodes.size || tree.root == 0) return false;

    // Released nodes have no parent. Only the root can be live without one.
    const u32 parent = tree.nodes.data[node].parent;
    if (parent == 0) return node == tree.root;
    return parent < tree.nodes.size && (tree.nodes.data[parent].left == node || tree.nodes.data[parent].right == node);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr u32 find_node(const Binary_Tree<T> &tree, const T &value, const Less &less) noexcept {
    return detail::find_tree_node(tree, value, less);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 find_node(const Binary_Tree<T> &tree, const T &value) noexcept {
    return find_node(tree, value, detail::Tree_Less_Than{});
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *try_get_value(const Binary_Tree<T> &tree, u32 node) noexcept {
    if (!is_live_tree_node(tree, node)) return nullptr;
    return &tree.nodes.data[node].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *get_value(const Binary_Tree<T> &tree, u32 node) noexcept {
    NOSTD_ASSERT(is_live_tree_node(tree, node), "Binary tree node (%) is not in the tree!", node);
    if (node == 0 || tree.nodes.data == nullptr || node >= tree.nodes.size) [[unlikely]] {
        NOSTD_PANIC("Binary tree node is not in the tree!");
    }
    return &tree.nodes.data[node].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_first(const Binary_Tree<T> &tree) noexcept {
    if (tree.root == 0) return 0;
    return detail::get_leftmost(tree, tree.root);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_last(const Binary_Tree<T> &tree) noexcept {
    if (tree.root == 0) return 0;
    return detail::get_rightmost(tree, tree.root);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_next(const Binary_Tree<T> &tree, u32 node) noexcept {
    NOSTD_ASSERT(is_live_tree_node(tree, node), "Binary tree node (%) is not in the tree!", node);
    if (node == 0 || tree.nodes.data == nullptr || node >= tree.nodes.size) [[unlikely]] {
        NOSTD_PANIC("Binary tree node is not in the tree!");
    }
    return detail::get_successor(tree, node);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_previous(const Binary_Tree<T> &tree, u32 node) noexcept {
    NOSTD_ASSERT(is_live_tree_node(tree, node), "Binary tree node (%) is not in the tree!", node);
    if (node == 0 || tree.nodes.data == nullptr || node >= tree.nodes.size) [[unlikely]] {
        NOSTD_PANIC("Binary tree node is not in the tree!");
    }
    return detail::get_predecessor(tree, node);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto begin(const Binary_Tree<T> &tree) noexcept -> Binary_Tree_Iterator<T> {
    return {
        .tree = &tree,
        .index = get_first(tree)
    };
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto end(const Binary_Tree<T> &tree) noexcept -> Binary_Tree_Iterator<T> {
    return {.tree = &tree};
}

template <Is_Character Char, Is_Trivial_Value T>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Binary_Tree<T> &value) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    append(buffer, static_cast<Char>('['));
    u32 node = value.root == 0 ? 0 : detail::get_leftmost(value, value.root);
    usize index = 0;
    while (node != 0) {
        if (index > 0) append_ascii(buffer, ", ");
        format_argument(buffer, value.nodes.data[node].value);
        node = detail::get_successor(value, node);
        index += 1;
    }
    append(buffer, static_cast<Char>(']'));
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u64 hash(const Binary_Tree<T> &tree) noexcept {
    if (tree.size == 0) return hash_range(Slice<const T>{});

    u32 node = detail::get_leftmost(tree, tree.root);
    if constexpr (Is_Character<T> || (sizeof(T) == 1 && (Is_Integer<T> || Is_Bool<T>))) {
        u64 result = FNV_64_OFFSET_BIAS;
        while (node != 0) {
            result = detail::hash_units<detail::Byte_Hash_Kind::FNV1A_64>(Slice{&tree.nodes.data[node].value, 1}, result);
            node = detail::get_successor(tree, node);
        }
        return result;
    } else {
        u64 result = knuth_hash(static_cast<u64>(tree.size));
        while (node != 0) {
            result = combine_hashes(result, hash(tree.nodes.data[node].value));
            node = detail::get_successor(tree, node);
        }
        return result;
    }
}



} // namespace nostd
