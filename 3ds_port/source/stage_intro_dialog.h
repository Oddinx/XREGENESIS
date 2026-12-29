#pragma once

#include "dialog.h"

class StageIntroDialog
{
public:
	template<int N>
	constexpr explicit StageIntroDialog(const DialogLine (&lines)[N])
		: m_lines(lines), m_count(N) {}

	void reset();
	void schedule(bool eligible, int delayTicks);
	// Fire queues the conversation during stage reset and counts it as shown at that point.
	void queueOnReset(bool eligible, int delayTicks);
	void update();
	bool waiting() const { return m_delayTicks > 0; }

private:
	const DialogLine* m_lines;
	int m_count;
	int m_delayTicks = 0;
	bool m_seen = false;
};
