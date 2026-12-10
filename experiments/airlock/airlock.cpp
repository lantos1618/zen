#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <vector>

namespace {

enum class Move { ToggleInner, ToggleOuter, MoveCrate, QuickCycle };
enum class QuickCycle { Disabled, Buggy, Corrected };
enum class Crate { Station, Chamber, Delivered };

constexpr std::array moves{Move::ToggleInner, Move::ToggleOuter, Move::MoveCrate, Move::QuickCycle};

struct State {
    bool inner_open = false;
    bool outer_open = false;
    Crate crate = Crate::Station;
};

bool operator==(State left, State right) {
    return left.inner_open == right.inner_open && left.outer_open == right.outer_open && left.crate == right.crate;
}

bool doors_interlocked(State state) {
    return !state.inner_open || !state.outer_open;
}

State step(State state, Move move, QuickCycle cycle) {
    switch (move) {
    case Move::ToggleInner:
        state.inner_open = !state.inner_open && !state.outer_open;
        break;
    case Move::ToggleOuter:
        state.outer_open = !state.outer_open && !state.inner_open;
        break;
    case Move::MoveCrate:
        if (state.crate == Crate::Station && state.inner_open) state.crate = Crate::Chamber;
        else if (state.crate == Crate::Chamber && state.outer_open) state.crate = Crate::Delivered;
        break;
    case Move::QuickCycle:
        if (cycle == QuickCycle::Corrected) state.inner_open = false;
        if (cycle != QuickCycle::Disabled) state.outer_open = true;
        break;
    }
    return state;
}

State replay(State state, const std::vector<Move>& sequence, QuickCycle cycle) {
    for (const auto move : sequence) state = step(state, move, cycle);
    return state;
}

struct Arrival {
    std::size_t predecessor;
    Move move;
};

struct ReachedState {
    State state;
    std::optional<Arrival> arrival;
};

std::vector<Move> path_to(const std::vector<ReachedState>& reached, std::size_t index) {
    std::vector<Move> sequence;
    while (const auto& arrival = reached[index].arrival) {
        sequence.push_back(arrival->move);
        index = arrival->predecessor;
    }
    std::reverse(sequence.begin(), sequence.end());
    return sequence;
}

std::optional<std::vector<Move>> find_counterexample(State initial, QuickCycle cycle) {
    std::vector<ReachedState> reached{{initial, std::nullopt}};
    for (std::size_t index = 0; index < reached.size(); ++index) {
        const auto state = reached[index].state;
        if (!doors_interlocked(state)) return path_to(reached, index);
        for (const auto move : moves) {
            if (move == Move::QuickCycle && cycle == QuickCycle::Disabled) continue;
            const auto next = step(state, move, cycle);
            const auto seen = std::any_of(reached.begin(), reached.end(), [&](const ReachedState& entry) {
                return entry.state == next;
            });
            if (!seen) reached.push_back({next, Arrival{index, move}});
        }
    }
    return std::nullopt;
}

const char* move_name(Move move) {
    switch (move) {
    case Move::ToggleInner: return "ToggleInner";
    case Move::ToggleOuter: return "ToggleOuter";
    case Move::MoveCrate: return "MoveCrate";
    case Move::QuickCycle: return "QuickCycle";
    }
    return "unknown move";
}

}  // namespace

int main() {
    const State initial{};
    const auto original = find_counterexample(initial, QuickCycle::Disabled);
    const auto buggy = find_counterexample(initial, QuickCycle::Buggy);
    const auto corrected = find_counterexample(initial, QuickCycle::Corrected);
    const auto invalid_initial = find_counterexample({true, true, Crate::Station}, QuickCycle::Disabled);
    const std::vector shortest{Move::ToggleInner, Move::QuickCycle};
    if (original || corrected || !buggy || *buggy != shortest ||
        doors_interlocked(replay(initial, *buggy, QuickCycle::Buggy)) ||
        !invalid_initial || !invalid_initial->empty()) {
        std::fputs("Airlock checks failed.\n", stderr);
        return 1;
    }

    std::puts("Original doors stay interlocked.");
    std::fputs("Buggy quick cycle counterexample", stdout);
    for (const auto move : *buggy) std::printf(" %s", move_name(move));
    std::puts("\nCorrected doors stay interlocked.");
}
