#include "stdafx.h"
#include "ra_dialogs.h"

#ifdef RPCS3_RA_ENABLED

#include "Emu/RetroAchievements.h"

#include <QMessageBox>

namespace ra_dialogs
{
	bool confirm_hardcore_restart(QWidget* parent)
	{
		return QMessageBox::question(parent,
			QObject::tr("Hardcore Mode"),
			QObject::tr("Enabling Hardcore Mode will restart the game.\nUnsaved progress will be lost.\n\nContinue?"),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::No) == QMessageBox::Yes;
	}

	bool allow_savestate_use(QWidget* parent)
	{
		if (!rpcs3::ra::is_hardcore_enforced())
		{
			return true;
		}

		const auto result = QMessageBox::question(parent,
			QObject::tr("Hardcore Mode"),
			QObject::tr("Savestates cannot be used in Hardcore Mode.\nDisable Hardcore Mode?"),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::No);

		if (result == QMessageBox::No)
		{
			return false;
		}

		rpcs3::ra::cancel_hardcore_enable();
		return true;
	}
}

#endif
