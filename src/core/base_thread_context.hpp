#pragma once

#include <platform/assert.hpp>
#include <platform/types.hpp>

#include <core/memory_arena.hpp>
#include <core/stack_array.hpp>

const i32 TempArenaCount = 2;

struct PlatformWorkQueue;
struct ThreadContext {
    i32 thread_id;
    i32 thread_idx;
    StackArray<MemoryArena*, TempArenaCount> arenas;
    PlatformWorkQueue* queue;
};

inline global_variable thread_local ThreadContext* thread_tcxt = nullptr;

struct ThreadCheckpoint {
    StackArray<i32, TempArenaCount> arena_temp_count;
    StackArray<Size, TempArenaCount> arena_size;
};

auto inline tctx_checkpoint(ThreadContext* tctx) -> ThreadCheckpoint {
    ThreadCheckpoint result = {};
    for (i32 i = 0; i < TempArenaCount; i++) {
        result.arena_temp_count[i] = tctx->arenas[i]->temp_count;
        result.arena_size[i] = tctx->arenas[i]->size;
    }
    return result;
}

auto inline tctx_check_integrity(ThreadContext* tctx, ThreadCheckpoint* cp) -> void {
    for (i32 i = 0; i < TempArenaCount; i++) {
        Assert(tctx->arenas[i]->temp_count == cp->arena_temp_count[i]);
        Assert(tctx->arenas[i]->size == cp->arena_size[i]);
    }
}

inline auto set_tctx_selected(ThreadContext* context) -> void {
    thread_tcxt = context;
}

inline auto tctx_selected() -> ThreadContext* {
    Assert(thread_tcxt);
    return thread_tcxt;
}

inline auto tctx_get_scratch(MemoryArena** conflicts, Size count) -> MemoryArena* {
    ThreadContext* tcxt = tctx_selected();
    for (MemoryArena* candiate : tcxt->arenas) {
        bool has_conflict = false;

        for (Size i = 0; i < count; i++) {
            if (conflicts[i] == candiate) {
                has_conflict = true;
                break;
            }
        }

        if (!has_conflict) {
            return candiate;
        }
    }

    return nullptr;
}

inline auto scratch_begin(MemoryArena** conflicts = {}, Size count = 0) -> Temp {
    MemoryArena* arena = tctx_get_scratch(conflicts, count);
    return temp_begin(arena);
}

inline auto scratch_end(Temp temp) -> void {
    temp_end(temp);
}
