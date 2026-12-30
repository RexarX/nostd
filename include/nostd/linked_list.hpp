#pragma once

#include <nostd/algorithm.hpp>
#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/checked.hpp>
#include <nostd/hash.hpp>
#include <nostd/meta.hpp>
#include <nostd/panic.hpp>
#include <nostd/sort.hpp>
#include <nostd/types.hpp>
#include <nostd/mem/allocator.hpp>
#include <nostd/detail/format_string.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

// Slot 0 is the sentinel. It is not an element. A node handle of 0 means "none",
// and the list is circular through the sentinel, so insert and remove do not
// branch on the ends. Removed indices sit on `free_head` and are reused.
// format_one, hash, and operator== walk from first to last. sort writes values
// back along that walk and leaves the node links in place.
template <Is_Trivial_Value T>
struct Linked_List_Node {
    T value      = {};
    u32 next     = 0;
    u32 previous = 0;
};

template <Is_Trivial_Value T>
struct Linked_List {
    Array<Linked_List_Node<T>> nodes;
    usize size    = 0;
    u32 free_head = 0;
};

template <Is_Trivial_Value T>
struct Linked_List_Pop_Result {
    T value     = {};
    bool popped = false;
};

template <typename Node>
struct Linked_List_Iterator {
    Node *nodes = nullptr;
    u32 index   = 0;
};

namespace detail {

template <Is_Trivial_Value T>
constexpr void ensure_list_sentinel(Linked_List<T> *list) noexcept {
    if (list->nodes.size != 0) return;
    Linked_List_Node<T> sentinel;
    append(&list->nodes, sentinel);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 acquire_list_node(Linked_List<T> *list) noexcept {
    if (list->free_head != 0) {
        const u32 index = list->free_head;
        list->free_head = list->nodes.data[index].next;
        return index;
    }

    ensure_list_sentinel(list);
    if (list->nodes.size > U32_MAX) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list node index exceeds u32 (size: %)!", list->nodes.size);
        NOSTD_PANIC("Linked list node index exceeds u32!");
    }

    Linked_List_Node<T> node;
    append(&list->nodes, node);
    return static_cast<u32>(list->nodes.size - 1);
}

template <Is_Trivial_Value T>
constexpr void link_before(Linked_List<T> *list, u32 before, u32 index) noexcept {
    Linked_List_Node<T> *nodes = list->nodes.data;
    const u32 previous = nodes[before].previous;
    nodes[index].next      = before;
    nodes[index].previous  = previous;
    nodes[previous].next   = index;
    nodes[before].previous = index;
}

template <Is_Trivial_Value T>
constexpr void unlink_node(Linked_List<T> *list, u32 index) noexcept {
    Linked_List_Node<T> *nodes = list->nodes.data;
    const u32 next     = nodes[index].next;
    const u32 previous = nodes[index].previous;
    nodes[previous].next  = next;
    nodes[next].previous  = previous;
    nodes[index].next     = list->free_head;
    nodes[index].previous = 0;
    list->free_head = index;
    list->size -= 1;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr u32 find_list_node(const Linked_List<T> &list, const U &value) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "find_node() expects the element type to support ==!");
    if (list.nodes.size == 0) return 0;

    u32 current = list.nodes.data[0].next;
    while (current != 0) {
        if (Default_Equal{}(list.nodes.data[current].value, value)) return current;
        current = list.nodes.data[current].next;
    }
    return 0;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr nostd::Array<T> copy_list_values(const Linked_List<T> &list) noexcept {
    nostd::Array<T> values;
    init(&values, list.size, list.nodes.allocator);
    if (list.size == 0 || list.nodes.size == 0) return values;

    u32 node = list.nodes.data[0].next;
    while (node != 0) {
        append(&values, list.nodes.data[node].value);
        node = list.nodes.data[node].next;
    }
    return values;
}

template <Is_Trivial_Value T>
constexpr void write_list_values(Linked_List<T> *list, Slice<const Identity<T>> values) noexcept {
    u32 node = list->nodes.data[0].next;
    for (usize index = 0; index < values.size; index += 1) {
        list->nodes.data[node].value = values.data[index];
        node = list->nodes.data[node].next;
    }
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool has_list_room(const Linked_List<T> &list, usize count) noexcept {
    // All slots except the sentinel and live nodes are available, including free nodes.
    return count == 0 || (list.nodes.capacity > list.size && count < list.nodes.capacity - list.size &&
                          count <= U32_MAX - list.size);
}

} // namespace detail

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_live_node(const Linked_List<T> &list, u32 node) noexcept;

template <Is_Trivial_Value T>
constexpr void init(Linked_List<T> *list, usize capacity = 0, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (capacity > U32_MAX) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list capacity (%) exceeds u32!", capacity);
        NOSTD_PANIC("Linked list capacity exceeds u32!");
    }

    usize slots = 0;
    if (capacity > 0 && !try_add(&slots, capacity, usize{1})) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list capacity (%) exceeds u32!", capacity);
        NOSTD_PANIC("Linked list capacity exceeds u32!");
    }

    init(&list->nodes, slots, allocator);
    list->size      = 0;
    list->free_head = 0;
}

template <Is_Trivial_Value T>
constexpr void init_with_allocator(Linked_List<T> *list, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(list != nullptr);
    init(list, 0, allocator);
}

template <Is_Trivial_Value T>
constexpr void destroy(Linked_List<T> *list) noexcept {
    NOSTD_ASSERT(list != nullptr);

    destroy(&list->nodes);
    list->size      = 0;
    list->free_head = 0;
}

template <Is_Trivial_Value T>
constexpr void clear(Linked_List<T> *list) noexcept {
    NOSTD_ASSERT(list != nullptr);

    clear(&list->nodes);
    list->size      = 0;
    list->free_head = 0;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_reserve(Linked_List<T> *list, usize capacity) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (capacity == 0) return true;
    usize slots = 0;
    return capacity <= U32_MAX && try_add(&slots, capacity, usize{1}) && try_reserve(&list->nodes, slots);
}

template <Is_Trivial_Value T>
constexpr void reserve(Linked_List<T> *list, usize capacity) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (try_reserve(list, capacity)) [[likely]] {
        return;
    }
    if (capacity > U32_MAX || capacity == USIZE_MAX) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list capacity (%) exceeds u32!", capacity);
        NOSTD_PANIC("Linked list capacity exceeds u32!");
    }
    NOSTD_PANIC("Linked list allocation failed!");
}

// Drops spare slot storage. Live and free indices stay valid.
template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool try_shrink_to_fit(Linked_List<T> *list) noexcept {
    NOSTD_ASSERT(list != nullptr);
    return try_shrink_to_fit(&list->nodes);
}

template <Is_Trivial_Value T>
constexpr void shrink_to_fit(Linked_List<T> *list) noexcept {
    NOSTD_ASSERT(list != nullptr);
    shrink_to_fit(&list->nodes);
}

template <Is_Trivial_Value T>
constexpr void fill(Linked_List<T> *list, const T &value) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (list->size == 0) return;
    for (u32 node = list->nodes[0].next; node != 0; node = list->nodes[node].next) {
        list->nodes[node].value = value;
    }
}

template <Is_Trivial_Value T>
constexpr u32 append(Linked_List<T> *list, const T &value) noexcept {
    NOSTD_ASSERT(list != nullptr);

    const T saved   = value;
    u32 index = detail::acquire_list_node(list);
    detail::link_before(list, 0, index);
    list->nodes.data[index].value = saved;
    list->size += 1;
    return index;
}

template <Is_Trivial_Value T>
constexpr void append(Linked_List<T> *list, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);
    for (usize index = 0; index < values.size; index += 1) {
        append(list, values[index]);
    }
}

template <Is_Trivial_Value T>
constexpr bool try_append(Linked_List<T> *list, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (!detail::has_list_room(*list, values.size)) return false;
    append(list, values);
    return true;
}

template <Is_Trivial_Value T>
constexpr u32 prepend(Linked_List<T> *list, const T &value) noexcept {
    NOSTD_ASSERT(list != nullptr);

    const T saved    = value;
    u32 index  = detail::acquire_list_node(list);
    const u32 before = list->nodes.data[0].next;
    detail::link_before(list, before, index);
    list->nodes.data[index].value = saved;
    list->size += 1;
    return index;
}

template <Is_Trivial_Value T>
constexpr void prepend(Linked_List<T> *list, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);
    for (usize index = values.size; index > 0; index -= 1) {
        prepend(list, values[index - 1]);
    }
}

template <Is_Trivial_Value T>
constexpr bool try_prepend(Linked_List<T> *list, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (!detail::has_list_room(*list, values.size)) return false;
    prepend(list, values);
    return true;
}

template <Is_Trivial_Value T>
constexpr u32 insert_after(Linked_List<T> *list, u32 node, const T &value) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!is_live_node(*list, node)) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list node (%) is not live!", node);
        NOSTD_PANIC("Linked list node is not live!");
    }

    const T saved    = value;
    u32 index  = detail::acquire_list_node(list);
    const u32 before = list->nodes.data[node].next;
    detail::link_before(list, before, index);
    list->nodes.data[index].value = saved;
    list->size += 1;
    return index;
}

template <Is_Trivial_Value T>
constexpr void insert_after(Linked_List<T> *list, u32 node, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);
    for (usize index = values.size; index > 0; index -= 1) {
        insert_after(list, node, values[index - 1]);
    }
}

template <Is_Trivial_Value T>
constexpr u32 try_insert_after(Linked_List<T> *list, u32 node, const T &value) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (!is_live_node(*list, node)) return 0;
    if (list->free_head == 0 && (list->nodes.size >= list->nodes.capacity || list->nodes.size > U32_MAX)) return 0;
    return insert_after(list, node, value);
}

template <Is_Trivial_Value T>
constexpr bool try_insert_after(Linked_List<T> *list, u32 node, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (!is_live_node(*list, node) || !detail::has_list_room(*list, values.size)) return false;
    insert_after(list, node, values);
    return true;
}

template <Is_Trivial_Value T>
constexpr u32 insert_before(Linked_List<T> *list, u32 node, const T &value) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!is_live_node(*list, node)) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list node (%) is not live!", node);
        NOSTD_PANIC("Linked list node is not live!");
    }

    const T saved   = value;
    u32 index = detail::acquire_list_node(list);
    detail::link_before(list, node, index);
    list->nodes.data[index].value = saved;
    list->size += 1;
    return index;
}

template <Is_Trivial_Value T>
constexpr void insert_before(Linked_List<T> *list, u32 node, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);
    for (usize index = 0; index < values.size; index += 1) {
        insert_before(list, node, values[index]);
    }
}

template <Is_Trivial_Value T>
constexpr u32 try_insert_before(Linked_List<T> *list, u32 node, const T &value) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (!is_live_node(*list, node)) return 0;
    if (list->free_head == 0 && (list->nodes.size >= list->nodes.capacity || list->nodes.size > U32_MAX)) return 0;
    return insert_before(list, node, value);
}

template <Is_Trivial_Value T>
constexpr bool try_insert_before(Linked_List<T> *list, u32 node, Slice<const Identity<T>> values) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (!is_live_node(*list, node) || !detail::has_list_room(*list, values.size)) return false;
    insert_before(list, node, values);
    return true;
}

template <Is_Trivial_Value T>
constexpr bool try_remove(Linked_List<T> *list, u32 node) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (!is_live_node(*list, node)) return false;
    detail::unlink_node(list, node);
    return true;
}

template <Is_Trivial_Value T>
constexpr bool try_remove(Linked_List<T> *list, u32 node, usize count) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (count == 0) return true;
    if (count > list->size || !is_live_node(*list, node)) return false;
    u32 current = node;
    for (usize index = 1; index < count; index += 1) {
        current = list->nodes.data[current].next;
        if (current == 0) return false;
    }
    for (usize index = 0; index < count; index += 1) {
        const u32 next = list->nodes.data[node].next;
        detail::unlink_node(list, node);
        node = next;
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void remove(Linked_List<T> *list, u32 node) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!try_remove(list, node)) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list node (%) is not live!", node);
        NOSTD_PANIC("Linked list node is not live!");
    }
}

template <Is_Trivial_Value T>
constexpr void remove(Linked_List<T> *list, u32 node, usize count) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!try_remove(list, node, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot remove % nodes starting at node %!", count, node);
        NOSTD_PANIC("Linked list range is out of bounds!");
    }
}

template <Is_Trivial_Value T>
constexpr T pop_first(Linked_List<T> *list) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (list->size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list is empty!");
        NOSTD_PANIC("Linked list is empty!");
    }

    const u32 node = list->nodes.data[0].next;
    T value        = list->nodes.data[node].value;
    detail::unlink_node(list, node);
    return value;
}

template <Is_Trivial_Value T>
constexpr auto try_pop_first(Linked_List<T> *list) noexcept -> Linked_List_Pop_Result<T> {
    NOSTD_ASSERT(list != nullptr);
    if (list->size == 0) return {};
    return {
        .value = pop_first(list),
        .popped = true
    };
}

template <Is_Trivial_Value T>
constexpr bool try_pop_first(Linked_List<T> *list, usize count) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (count > list->size) return false;
    for (usize index = 0; index < count; index += 1) {
        detail::unlink_node(list, list->nodes.data[0].next);
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void pop_first(Linked_List<T> *list, usize count) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!try_pop_first(list, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from linked list!", count);
        NOSTD_PANIC("Not enough elements in linked list!");
    }
}

template <Is_Trivial_Value T>
constexpr bool try_pop_first(Linked_List<T> *list, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(list != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > list->size) return false;
    for (usize index = 0; index < output.size; index += 1) {
        output.data[index] = pop_first(list);
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void pop_first(Linked_List<T> *list, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!try_pop_first(list, output)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from linked list!", output.size);
        NOSTD_PANIC("Not enough elements in linked list!");
    }
}

template <Is_Trivial_Value T>
constexpr T pop_last(Linked_List<T> *list) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (list->size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "Linked list is empty!");
        NOSTD_PANIC("Linked list is empty!");
    }

    const u32 node = list->nodes.data[0].previous;
    T value        = list->nodes.data[node].value;
    detail::unlink_node(list, node);
    return value;
}

template <Is_Trivial_Value T>
constexpr auto try_pop_last(Linked_List<T> *list) noexcept -> Linked_List_Pop_Result<T> {
    NOSTD_ASSERT(list != nullptr);
    if (list->size == 0) return {};
    return {
        .value = pop_last(list),
        .popped = true
    };
}

template <Is_Trivial_Value T>
constexpr bool try_pop_last(Linked_List<T> *list, usize count) noexcept {
    NOSTD_ASSERT(list != nullptr);

    if (count > list->size) return false;
    for (usize index = 0; index < count; index += 1) {
        detail::unlink_node(list, list->nodes.data[0].previous);
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void pop_last(Linked_List<T> *list, usize count) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!try_pop_last(list, count)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from linked list!", count);
        NOSTD_PANIC("Not enough elements in linked list!");
    }
}

template <Is_Trivial_Value T>
constexpr bool try_pop_last(Linked_List<T> *list, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(list != nullptr);
    NOSTD_ASSERT(output.data != nullptr || output.size == 0);

    if (output.size > list->size) return false;
    for (usize index = 0; index < output.size; index += 1) {
        output.data[index] = pop_last(list);
    }
    return true;
}

template <Is_Trivial_Value T>
constexpr void pop_last(Linked_List<T> *list, Slice<Identity<T>> output) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!try_pop_last(list, output)) [[unlikely]] {
        NOSTD_ASSERT(false, "Cannot pop % elements from linked list!", output.size);
        NOSTD_PANIC("Not enough elements in linked list!");
    }
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &min(const Linked_List<T> &list) noexcept {
    static_assert(Is_Less_Comparable<T>, "min() expects the element type to support <!");
    if (list.size == 0 || list.nodes.size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "min() expects a non-empty range (size: %)!", list.size);
        NOSTD_PANIC("min() expects a non-empty range!");
    }

    u32 best    = list.nodes.data[0].next;
    u32 current = list.nodes.data[best].next;
    while (current != 0) {
        if (list.nodes.data[current].value < list.nodes.data[best].value) best = current;
        current = list.nodes.data[current].next;
    }
    return list.nodes.data[best].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T &max(const Linked_List<T> &list) noexcept {
    static_assert(Is_Less_Comparable<T>, "max() expects the element type to support <!");
    if (list.size == 0 || list.nodes.size == 0) [[unlikely]] {
        NOSTD_ASSERT(false, "max() expects a non-empty range (size: %)!", list.size);
        NOSTD_PANIC("max() expects a non-empty range!");
    }

    u32 best    = list.nodes.data[0].next;
    u32 current = list.nodes.data[best].next;
    while (current != 0) {
        if (list.nodes.data[best].value < list.nodes.data[current].value) best = current;
        current = list.nodes.data[current].next;
    }
    return list.nodes.data[best].value;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr usize count(const Linked_List<T> &list, const U &value) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "count() expects the element type to support ==!");
    if (list.size == 0 || list.nodes.size == 0) return 0;

    usize found = 0;
    u32 node    = list.nodes.data[0].next;
    while (node != 0) {
        if (Default_Equal{}(list.nodes.data[node].value, value)) found += 1;
        node = list.nodes.data[node].next;
    }
    return found;
}

template <typename Node>
constexpr auto operator++(Linked_List_Iterator<Node> &iterator) noexcept -> Linked_List_Iterator<Node> & {
    NOSTD_ASSERT(iterator.nodes != nullptr && iterator.index != 0);
    iterator.index = iterator.nodes[iterator.index].next;
    return iterator;
}

template <typename Node>
constexpr auto operator--(Linked_List_Iterator<Node> &iterator) noexcept -> Linked_List_Iterator<Node> & {
    NOSTD_ASSERT(iterator.nodes != nullptr);
    iterator.index = iterator.nodes[iterator.index].previous;
    NOSTD_ASSERT(iterator.index != 0);
    return iterator;
}

template <typename Node>
constexpr auto operator++(Linked_List_Iterator<Node> &iterator, int) noexcept -> Linked_List_Iterator<Node> {
    auto previous = iterator;
    ++iterator;
    return previous;
}

template <typename Node>
constexpr auto operator--(Linked_List_Iterator<Node> &iterator, int) noexcept -> Linked_List_Iterator<Node> {
    auto previous = iterator;
    --iterator;
    return previous;
}

template <typename Node>
constexpr auto operator+=(
        Linked_List_Iterator<Node> &iterator,
        ssize offset) noexcept -> Linked_List_Iterator<Node> & {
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

template <typename Node>
constexpr auto operator-=(
        Linked_List_Iterator<Node> &iterator,
        ssize offset) noexcept -> Linked_List_Iterator<Node> & {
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

template <typename Node>
[[nodiscard]] constexpr auto operator+(
        Linked_List_Iterator<Node> iterator,
        ssize offset) noexcept -> Linked_List_Iterator<Node> {
    iterator += offset;
    return iterator;
}

template <typename Node>
[[nodiscard]] constexpr auto operator-(
        Linked_List_Iterator<Node> iterator,
        ssize offset) noexcept -> Linked_List_Iterator<Node> {
    iterator -= offset;
    return iterator;
}

template <typename Node>
[[nodiscard]] constexpr auto operator*(const Linked_List_Iterator<Node> &iterator) noexcept -> decltype(auto) {
    NOSTD_ASSERT(iterator.nodes != nullptr && iterator.index != 0);
    return (iterator.nodes[iterator.index].value);
}

template <typename Node>
[[nodiscard]] constexpr bool operator==(
        const Linked_List_Iterator<Node> &left,
        const Linked_List_Iterator<Node> &right) noexcept {
    return left.nodes == right.nodes && left.index == right.index;
}

template <typename Node>
[[nodiscard]] constexpr bool operator!=(
        const Linked_List_Iterator<Node> &left,
        const Linked_List_Iterator<Node> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr bool operator==(const Linked_List<T> &left, const Linked_List<U> &right) noexcept {
    static_assert(Is_Equal_Comparable<T, U>, "operator==() expects the element types to support ==!");
    if (left.size != right.size) return false;
    if (left.size == 0) return true;

    u32 left_node  = left.nodes.data[0].next;
    u32 right_node = right.nodes.data[0].next;
    while (left_node != 0) {
        if (!Default_Equal{}(left.nodes.data[left_node].value, right.nodes.data[right_node].value)) return false;
        left_node  = left.nodes.data[left_node].next;
        right_node = right.nodes.data[right_node].next;
    }
    return true;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr bool operator!=(const Linked_List<T> &left, const Linked_List<U> &right) noexcept {
    return !(left == right);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_empty(const Linked_List<T> &list) noexcept {
    return list.size == 0;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr bool contains(const Linked_List<T> &list, const U &value) noexcept {
    return detail::find_list_node(list, value) != 0;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_live_node(const Linked_List<T> &list, u32 node) noexcept {
    if (node == 0 || list.nodes.data == nullptr || node >= list.nodes.size) return false;

    // A freed node has previous == 0 and is never the sentinel's next node.
    const u32 previous = list.nodes.data[node].previous;
    return previous < list.nodes.size && list.nodes.data[previous].next == node;
}

template <Is_Trivial_Value T, typename U>
[[nodiscard]] constexpr u32 find_node(const Linked_List<T> &list, const U &value) noexcept {
    return detail::find_list_node(list, value);
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *try_get_value(Linked_List<T> *list, u32 node) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (!is_live_node(*list, node)) return nullptr;
    return &list->nodes.data[node].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *try_get_value(const Linked_List<T> &list, u32 node) noexcept {
    if (!is_live_node(list, node)) return nullptr;
    return &list.nodes.data[node].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr T *get_value(Linked_List<T> *list, u32 node) noexcept {
    NOSTD_ASSERT(list != nullptr);
    NOSTD_ASSERT(is_live_node(*list, node), "Linked list node (%) is not live!", node);
    if (node == 0 || list->nodes.data == nullptr || node >= list->nodes.size) [[unlikely]] {
        NOSTD_PANIC("Linked list node is not live!");
    }

    return &list->nodes.data[node].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr const T *get_value(const Linked_List<T> &list, u32 node) noexcept {
    NOSTD_ASSERT(is_live_node(list, node), "Linked list node (%) is not live!", node);
    if (node == 0 || list.nodes.data == nullptr || node >= list.nodes.size) [[unlikely]] {
        NOSTD_PANIC("Linked list node is not live!");
    }

    return &list.nodes.data[node].value;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_first(const Linked_List<T> &list) noexcept {
    if (list.size == 0 || list.nodes.size == 0) return 0;
    return list.nodes.data[0].next;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_last(const Linked_List<T> &list) noexcept {
    if (list.size == 0 || list.nodes.size == 0) return 0;
    return list.nodes.data[0].previous;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_next(const Linked_List<T> &list, u32 node) noexcept {
    NOSTD_ASSERT(is_live_node(list, node), "Linked list node (%) is not live!", node);
    if (node == 0 || list.nodes.data == nullptr || node >= list.nodes.size) [[unlikely]] {
        NOSTD_PANIC("Linked list node is not live!");
    }

    return list.nodes.data[node].next;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u32 get_previous(const Linked_List<T> &list, u32 node) noexcept {
    NOSTD_ASSERT(is_live_node(list, node), "Linked list node (%) is not live!", node);
    if (node == 0 || list.nodes.data == nullptr || node >= list.nodes.size) [[unlikely]] {
        NOSTD_PANIC("Linked list node is not live!");
    }

    return list.nodes.data[node].previous;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto begin(Linked_List<T> &list) noexcept -> Linked_List_Iterator<Linked_List_Node<T>> {
    if (list.nodes.size == 0) return {};
    return {
        .nodes = list.nodes.data,
        .index = list.nodes.data[0].next
    };
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto begin(const Linked_List<T> &list) noexcept
        -> Linked_List_Iterator<const Linked_List_Node<T>> {
    if (list.nodes.size == 0) return {};
    return {
        .nodes = list.nodes.data,
        .index = list.nodes.data[0].next
    };
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto end(Linked_List<T> &list) noexcept -> Linked_List_Iterator<Linked_List_Node<T>> {
    if (list.nodes.size == 0) return {};
    return {.nodes = list.nodes.data};
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr auto end(const Linked_List<T> &list) noexcept
        -> Linked_List_Iterator<const Linked_List_Node<T>> {
    if (list.nodes.size == 0) return {};
    return {.nodes = list.nodes.data};
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void sort(Linked_List<T> *list, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (list->size <= 1) return;

    Array<T> values = detail::copy_list_values(*list);
    sort(&values, less, allocator);
    detail::write_list_values(list, values);
    destroy(&values);
}

template <Is_Trivial_Value T>
constexpr void sort(Linked_List<T> *list, Allocator allocator = get_allocator()) noexcept {
    static_assert(Is_Less_Comparable<T>, "sort() expects the element type to support <!");
    NOSTD_ASSERT(list != nullptr);
    if (list->size <= 1) return;

    Array<T> values = detail::copy_list_values(*list);
    sort(&values, allocator);
    detail::write_list_values(list, values);
    destroy(&values);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
constexpr void stable_sort(Linked_List<T> *list, const Less &less, Allocator allocator = get_allocator()) noexcept {
    NOSTD_ASSERT(list != nullptr);
    if (list->size <= 1) return;

    Array<T> values = detail::copy_list_values(*list);
    stable_sort(&values, less, allocator);
    detail::write_list_values(list, values);
    destroy(&values);
}

template <Is_Trivial_Value T>
constexpr void stable_sort(Linked_List<T> *list, Allocator allocator = get_allocator()) noexcept {
    static_assert(Is_Less_Comparable<T>, "stable_sort() expects the element type to support <!");
    NOSTD_ASSERT(list != nullptr);
    if (list->size <= 1) return;

    Array<T> values = detail::copy_list_values(*list);
    stable_sort(&values, allocator);
    detail::write_list_values(list, values);
    destroy(&values);
}

template <Is_Trivial_Value T, typename Less>
    requires Is_Less_Function<Less, T>
[[nodiscard]] constexpr bool is_sorted(const Linked_List<T> &list, const Less &less) noexcept {
    if (list.size <= 1 || list.nodes.size == 0) return true;

    u32 previous = list.nodes.data[0].next;
    u32 current  = list.nodes.data[previous].next;
    while (current != 0) {
        if (less(list.nodes.data[current].value, list.nodes.data[previous].value)) return false;
        previous = current;
        current  = list.nodes.data[current].next;
    }
    return true;
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr bool is_sorted(const Linked_List<T> &list) noexcept {
    static_assert(Is_Less_Comparable<T>, "is_sorted() expects the element type to support <!");
    return is_sorted(list, detail::Sort_Less_Than{});
}

template <Is_Character Char, Is_Trivial_Value T>
constexpr void format_one(Basic_Format_Buffer<Char> *buffer, const Linked_List<T> &value) noexcept {
    NOSTD_ASSERT(buffer != nullptr);

    append(buffer, static_cast<Char>('['));
    u32 node = value.nodes.size == 0 ? 0 : value.nodes.data[0].next;
    usize index = 0;
    while (node != 0) {
        if (index > 0) append_ascii(buffer, ", ");
        format_argument(buffer, value.nodes.data[node].value);
        node = value.nodes.data[node].next;
        index += 1;
    }
    append(buffer, static_cast<Char>(']'));
}

template <Is_Trivial_Value T>
[[nodiscard]] constexpr u64 hash(const Linked_List<T> &list) noexcept {
    if (list.size == 0) return hash_range(Slice<const T>{});

    u32 node = list.nodes.data[0].next;
    if constexpr (Is_Character<T> || (sizeof(T) == 1 && (Is_Integer<T> || Is_Bool<T>))) {
        u64 result = FNV_64_OFFSET_BIAS;
        while (node != 0) {
            result = detail::hash_units<detail::Byte_Hash_Kind::FNV1A_64>(Slice{&list.nodes.data[node].value, 1}, result);
            node = list.nodes.data[node].next;
        }
        return result;
    } else {
        u64 result = knuth_hash(static_cast<u64>(list.size));
        while (node != 0) {
            result = combine_hashes(result, hash(list.nodes.data[node].value));
            node = list.nodes.data[node].next;
        }
        return result;
    }
}

} // namespace nostd
