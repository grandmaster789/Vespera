#include <core/arena.h>

#include <clean-core/common/assert.hh>
#include <clean-core/container/fixed_array.hh>
#include <clean-core/container/vector.hh>
#include <clean-core/container/span.hh>

#include <cstdint>

using vespera::core::Arena;

struct Foo {
    int i = 123;
    float f = 3.14f;
};

struct Baz {
    bool b = true;
};

struct alignas(16) Aligned16 {
    char c;
};

int main() {
    // create<T> constructs a usable object
    cc::fixed_array<unsigned char, 1024> buffer = {};
    auto arena = vespera::core::create_arena(buffer);

    CC_ASSERT_ALWAYS(arena.capacity() == sizeof(buffer), "capacity must equal buffer size in bytes");

    Foo* foo = arena.create<Foo>();
    CC_ASSERT_ALWAYS(foo, "Expected allocation to succeed");
    CC_ASSERT_ALWAYS(foo->i == 123 && foo->f == 3.14f, "Expected default member initializers to run");
    foo->i = 456;
    foo->f = 2.718f;
    CC_ASSERT_ALWAYS(foo->i == 456, "Expected i == 456");
    CC_ASSERT_ALWAYS(foo->f == 2.718f, "Expected f == 2.718");

    // capacity is measured in bytes for non-byte element types
    cc::vector<Foo> foo_buffer;
    foo_buffer.resize_to_defaulted(256);
    auto arena2 = vespera::core::create_arena(foo_buffer);

    CC_ASSERT_ALWAYS(arena2.capacity() == foo_buffer.size() * sizeof(Foo), "capacity must be in bytes, not elements");

    auto* bar = arena2.create<Foo>(789, 3.33f);
    CC_ASSERT_ALWAYS(bar, "Expected allocation to succeed");
    CC_ASSERT_ALWAYS(bar->i == 789, "Expected i == 789");
    CC_ASSERT_ALWAYS(bar->f == 3.33f, "Expected f == 3.33");

    auto* baz = arena2.create<Baz>();
    CC_ASSERT_ALWAYS(baz, "Expected allocation to succeed");
    CC_ASSERT_ALWAYS(baz->b, "Expected baz->b == true");

    // create_array value-initializes and returns the start of the array
    arena.reset();
    CC_ASSERT_ALWAYS(arena.bytes_available() == arena.capacity(), "reset must free everything");

    auto ints = arena.create_array<int>(4);
    CC_ASSERT_ALWAYS(ints.size() == 4, "Expected 4 ints");
    for (int x : ints)
        CC_ASSERT_ALWAYS(x == 0, "Expected value-initialized ints");

    auto foos = arena.create_array<Foo>(3);
    CC_ASSERT_ALWAYS(foos.size() == 3, "Expected 3 Foos");
    for (const Foo& f : foos)
        CC_ASSERT_ALWAYS(f.i == 123, "Expected default-constructed Foos");

    // alignment is honoured after an odd-sized allocation
    arena.reset();
    arena.try_allocate(1, 1);
    auto* aligned = arena.create<Aligned16>();
    CC_ASSERT_ALWAYS(reinterpret_cast<std::uintptr_t>(aligned) % 16 == 0, "Expected 16-byte alignment");

    // exhaustion returns nullptr / empty span and never underflows
    arena.reset();
    while (arena.try_allocate(100, 1)) {}
    CC_ASSERT_ALWAYS(arena.bytes_available() < 100,                                 "Expected arena to be nearly full");
    CC_ASSERT_ALWAYS(arena.try_allocate(arena.bytes_available() + 1, 1) == nullptr, "Expected over-allocation to fail");
    CC_ASSERT_ALWAYS(arena.try_allocate(arena.bytes_available(), 1) != nullptr,     "Expected exact fit to succeed");
    CC_ASSERT_ALWAYS(arena.bytes_available() == 0,                                  "Expected arena to be full");
    CC_ASSERT_ALWAYS(arena.create<Foo>() == nullptr,                                "Expected create to fail when full");
    CC_ASSERT_ALWAYS(arena.create_array<int>(1).empty(),                            "Expected create_array to fail when full");

    // a count whose byte size wraps around must fail rather than allocate the wrapped size
    arena.reset();
    CC_ASSERT_ALWAYS(arena.create_array<Foo>(SIZE_MAX / sizeof(Foo) + 1).empty(), "Expected a wrapping count to fail");
    CC_ASSERT_ALWAYS(arena.bytes_available() == arena.capacity(),                 "A failed create_array must not consume space");

    // Padding larger than the remaining space
    {
        alignas(16) cc::fixed_array<std::byte, 1024> raw = {};
        Arena odd(cc::span(raw.data(), 1001)); // end at +1001, not 16-aligned

        CC_ASSERT_ALWAYS(odd.try_allocate(995, 1), "...");

        // cursor at +995, 6 bytes left; aligning to 16 needs 13 bytes of padding
        CC_ASSERT_ALWAYS(odd.try_allocate(1, 16) == nullptr, "padding past the end must fail");
        CC_ASSERT_ALWAYS(odd.bytes_available() == 6,         "a failed allocation must not consume space");
    }
}
