#ifndef VESPERA_CORE_ARENA_H
#define VESPERA_CORE_ARENA_H

#include <cstddef>
#include <type_traits>

#include <clean-core/container/span.hh>

namespace vespera::core {
    // Bump allocator over a caller-owned buffer. The arena does not own the
    // buffer; it must outlive the arena (and must not reallocate, e.g. a growing std::vector).
    // Construct from any contiguous container with create_arena(buffer).
    class Arena {
    public:
        explicit Arena(cc::span<std::byte> buffer) noexcept;

        Arena(const Arena&) = delete;
        Arena& operator=(const Arena&) = delete;

        Arena(Arena&&) = delete;
        Arena& operator=(Arena&&) = delete;

        // returns nullptr if the allocation fails
        std::byte* try_allocate(
            std::size_t num_bytes,
            std::size_t alignment = std::size_t{alignof(std::max_align_t)}
        ) noexcept;

        void reset() noexcept;
        [[nodiscard]] std::size_t capacity() const noexcept;
        [[nodiscard]] std::size_t bytes_available() const noexcept;

        template <typename T, typename... Args>
        requires
            std::is_trivially_destructible_v<T>
        T* create(Args&&... args);

        // returns an empty span if the allocation fails
        template <typename T>
        requires
            std::is_default_constructible_v<T> &&
            std::is_trivially_destructible_v<T>
        cc::span<T> create_array(std::size_t count);

    private:
        std::byte* m_Begin   = nullptr;
        std::byte* m_End     = nullptr;
        std::byte* m_Current = nullptr;
    };

    // Takes an lvalue so temporaries can't be used as backing storage.
    template <typename t_Buffer>
    requires requires (t_Buffer& b) {
        cc::as_mutable_bytes(cc::span(b));
    }
    Arena create_arena(t_Buffer& buffer) noexcept {
        return Arena(
            cc::as_mutable_bytes(
                cc::span(buffer)
            )
        );
    }
}

#include "arena.inl"

#endif
