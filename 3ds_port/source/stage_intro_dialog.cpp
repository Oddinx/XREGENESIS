#include "stage_intro_dialog.h"

void StageIntroDialog::reset()
{
	m_delayTicks = 0;
	m_seen = false;
}

void StageIntroDialog::schedule(bool eligible, int delayTicks)
{
	m_delayTicks = eligible && !m_seen && !dialogSkipsStory() ? delayTicks : 0;
}

void StageIntroDialog::queueOnReset(bool eligible, int delayTicks)
{
	if (eligible && !m_seen)
	{
		dialogStart(m_lines, m_count, delayTicks);
		m_seen = true;
	}
}

void StageIntroDialog::update()
{
	if (m_delayTicks > 0 && --m_delayTicks == 0)
		dialogStart(m_lines, m_count);
	if (!m_seen && dialogFinished(m_lines))
		m_seen = true;
}
