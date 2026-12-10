#pragma once

#ifdef RPCS3_RA_ENABLED

class QWidget;

namespace ra_dialogs
{
	bool confirm_hardcore_restart(QWidget* parent);

	bool allow_savestate_use(QWidget* parent);
}

#endif
