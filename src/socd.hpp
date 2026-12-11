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
//  - A keyboard doing its own SOCD answers "press key2 while key1 is held" with "release key1" + "press key2"
//    (either order, a few ms apart). The release of an action's last key is therefore held back for the window
//    (setWindow, default WINDOW seconds), and dropped together with a press of that same action that arrives inside it.
//    The same happens in reverse when the second key is let go while the first is still physically held:
//    "release key2" + "press key1".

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
	static constexpr double WINDOW = 0.002; // seconds, default hold-back window

	void setWindow(double seconds) { m_window = seconds; }
	double window() const { return m_window; }

	// a physical key bound to `action` went down (press = true) or up. `time` is the event's timestamp.
	// Resulting press/release commands for the game are appended to `out`.
	void onKey(Action action, uint16_t key, bool press, double time, std::vector<Output>& out) {
		flush(time, out); // a held-back release older than the window was a real release

		auto& keys = m_held[idx(action)];
		if (press) {
			if (!keys.insert(key).second) return; // already down, nothing changes
			if (action != Action::Jump) m_last = action;
		}
		else {
			if (keys.erase(key) == 0) return; // release of a key we never saw go down
		}
		resolve(time, out);
	}

	// emit held-back releases that are older than the window relative to `now`
	void flush(double now, std::vector<Output>& out) {
		for (size_t i = 0; i < 3; i++) {
			if (m_pending[i].active && m_pending[i].time + m_window < now) emitRelease(i, out);
		}
	}

	// forget everything (keys held, held-back releases, what the game was told)
	void reset() {
		for (auto& s : m_held) s.clear();
		for (auto& p : m_pending) p.active = false;
		m_down.fill(false);
		m_last = Action::Left;
	}

private:
	struct Pending {
		bool active = false;
		double time = 0;
	};

	static constexpr size_t idx(Action a) { return static_cast<size_t>(a); }
	static constexpr Action opposite(Action a) { return a == Action::Left ? Action::Right : Action::Left; }
	static constexpr bool horizontal(size_t i) { return i != 0; }

	std::array<std::unordered_set<uint16_t>, 3> m_held; // physical keys currently down, per action
	std::array<bool, 3> m_down{};                       // what the game has been told, per action
	std::array<Pending, 3> m_pending;                   // held-back releases
	Action m_last = Action::Left;                       // which of Left/Right was pressed most recently
	double m_window = WINDOW;

	void emitRelease(size_t i, std::vector<Output>& out) {
		double t = m_pending[i].active ? m_pending[i].time : 0;
		out.push_back({ static_cast<Action>(i), false, t });
		m_down[i] = false;
		m_pending[i].active = false;
	}

	void resolve(double time, std::vector<Output>& out) {
		bool hasJump = !m_held[0].empty();
		bool hasLeft = !m_held[1].empty();
		bool hasRight = !m_held[2].empty();

		// what should be down right now
		std::array<bool, 3> want{};
		want[0] = hasJump;
		want[1] = hasLeft && !(hasRight && m_last == Action::Right);
		want[2] = hasRight && !(hasLeft && m_last == Action::Left);

		// 1. things that must go up
		for (size_t i = 0; i < 3; i++) {
			if (want[i] || !m_down[i]) continue;

			bool keyStillHeld = !m_held[i].empty(); // lost to the other direction (priority), not a key release
			bool otherTakesOver = horizontal(i) && want[idx(opposite(static_cast<Action>(i)))]
				&& !m_down[idx(opposite(static_cast<Action>(i)))];

			if (keyStillHeld || otherTakesOver) { // release right away, before the press that replaces it
				m_pending[i] = { true, time };
				emitRelease(i, out);
			}
			else if (!m_pending[i].active) {
				m_pending[i] = { true, time }; // last key let go: hold the release back for a moment
			}
		}

		// 2. things that must go down
		for (size_t i = 0; i < 3; i++) {
			if (!want[i]) continue;

			if (m_down[i]) {
				m_pending[i].active = false; // release + press back to back: it never really went up
				continue;
			}

			if (horizontal(i)) { // don't leave the opposite direction down next to this one
				size_t o = idx(opposite(static_cast<Action>(i)));
				if (m_pending[o].active) emitRelease(o, out);
			}
			out.push_back({ static_cast<Action>(i), true, time });
			m_down[i] = true;
		}
	}
};

} // namespace socd
