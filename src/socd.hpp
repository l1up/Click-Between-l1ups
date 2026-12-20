#pragma once

// "Force SOCD": the mod's own Last Input Priority for player 1's keyboard keys (Linux/Wine keyboard path).
// It does not depend on what the keyboard itself does, so it works with keyboard SOCD (Wooting Snappy Tappy etc.)
// switched on or off. No Geode / game dependencies here on purpose, so the logic can be unit tested on its own.
//
// Rules:
//  - Several keys can be bound to one action. The action is down while ANY of its keys is down.
//  - Left and Right cancel each other: when both are held, the one pressed LAST wins. If the winner is let go
//    while the other is still held, the other one takes over again.
//  - Jump never conflicts with Left/Right.
//  - Nothing is delayed: an action goes up the moment its last key goes up.
//  - Optional "re-click" (setReclick): pressing a second Jump key while Jump is already held sends a release and a
//    press with the same timestamp (a click) and the action stays held afterwards.

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_set>
#include <vector>

namespace socd {

enum class Action : uint8_t { Jump = 0, Left = 1, Right = 2 };

struct Output {
	Action action;
	bool push; // true = press, false = release
	double time; // seconds, same clock as the input events
};

class LastInputPriority {
public:
	void setReclick(bool on) { m_reclick = on; }

	// a physical key bound to `action` went down (press = true) or up. `time` is the event's timestamp.
	// Resulting press/release commands for the game are appended to `out`.
	void onKey(Action action, uint16_t key, bool press, double time, std::vector<Output>& out) {
		auto& keys = m_held[idx(action)];
		if (press) {
			if (!keys.insert(key).second) return; // already down, nothing changes
			if (m_reclick && action == Action::Jump && keys.size() > 1 && m_down[idx(action)]) {
				// another jump key is already holding it: click anyway, and stay held
				out.push_back({ action, false, time });
				out.push_back({ action, true, time });
				return;
			}
			if (action != Action::Jump) m_last = action;
		}
		else {
			if (keys.erase(key) == 0) return; // release of a key we never saw go down
		}
		resolve(time, out);
	}

	// forget everything (keys held, what the game was told)
	void reset() {
		for (auto& s : m_held) s.clear();
		m_down.fill(false);
		m_last = Action::Left;
	}

private:
	static constexpr size_t idx(Action a) { return static_cast<size_t>(a); }

	std::array<std::unordered_set<uint16_t>, 3> m_held; // physical keys currently down, per action
	std::array<bool, 3> m_down{};                       // what the game has been told, per action
	Action m_last = Action::Left;                       // which of Left/Right was pressed most recently
	bool m_reclick = false;

	void resolve(double time, std::vector<Output>& out) {
		bool hasJump = !m_held[0].empty();
		bool hasLeft = !m_held[1].empty();
		bool hasRight = !m_held[2].empty();

		// what should be down right now
		std::array<bool, 3> want{};
		want[0] = hasJump;
		want[1] = hasLeft && !(hasRight && m_last == Action::Right);
		want[2] = hasRight && !(hasLeft && m_last == Action::Left);

		// releases first, so the game never sees two opposite directions down at once
		for (size_t i = 0; i < 3; i++) {
			if (want[i] || !m_down[i]) continue;
			out.push_back({ static_cast<Action>(i), false, time });
			m_down[i] = false;
		}
		for (size_t i = 0; i < 3; i++) {
			if (!want[i] || m_down[i]) continue;
			out.push_back({ static_cast<Action>(i), true, time });
			m_down[i] = true;
		}
	}
};

} // namespace socd
