#include "stdafx.h"
#include "ra_settings_dialog.h"
#include "ra_dialogs.h"
#include "downloader.h"

#ifdef RPCS3_RA_ENABLED

#include "Emu/RetroAchievements.h"
#include "Emu/ra_config.h"
#include "Emu/System.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

static constexpr int avatar_size = 48;

static QLabel* make_section_header(const QString& text, QWidget* parent)
{
	QLabel* label = new QLabel(text, parent);
	label->setForegroundRole(QPalette::Link);
	QFont font = label->font();
	font.setBold(true);
	label->setFont(font);
	return label;
}

static QFrame* make_separator(QWidget* parent)
{
	QFrame* line = new QFrame(parent);
	line->setFrameShape(QFrame::HLine);
	line->setFrameShadow(QFrame::Sunken);
	return line;
}

static void bind_notice_toggle(QDialog* dialog, QCheckBox* box, cfg::_bool& setting, const QString& title, const QString& enabled_text, const QString& disabled_text)
{
	QObject::connect(box, &QCheckBox::toggled, dialog, [dialog, &setting, title, enabled_text, disabled_text](bool checked)
	{
		setting.set(checked);
		g_cfg_ra.save();
		if (!Emu.IsStopped())
		{
			QMessageBox::information(dialog, title, checked ? enabled_text : disabled_text);
		}
	});
}

static void bind_restart_toggle(QDialog* dialog, QCheckBox* box, cfg::_bool& setting, const QString& title, void (*apply)(bool))
{
	QObject::connect(box, &QCheckBox::toggled, dialog, [dialog, box, &setting, title, apply](bool checked)
	{
		if (!Emu.IsStopped())
		{
			const auto result = QMessageBox::question(dialog, title,
				ra_settings_dialog::tr("Changing this setting requires reloading the game.\nUnsaved progress will be lost.\n\nContinue?"),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
			if (result == QMessageBox::No)
			{
				QSignalBlocker blocker(box);
				box->setChecked(!checked);
				return;
			}
		}
		setting.set(checked);
		g_cfg_ra.save();
		apply(checked);
		if (!Emu.IsStopped())
		{
			Emu.Restart(false);
		}
	});
}

void ra_settings_dialog::add_user_card(QVBoxLayout* main_layout)
{
	m_user_card = new QFrame(this);
	m_user_card->setFrameShape(QFrame::StyledPanel);
	m_user_card->setFrameShadow(QFrame::Raised);
	QHBoxLayout* card_layout = new QHBoxLayout(m_user_card);
	card_layout->setContentsMargins(8, 8, 8, 8);

	m_avatar_label = new QLabel(this);
	m_avatar_label->setFixedSize(avatar_size, avatar_size);
	m_avatar_label->setAlignment(Qt::AlignCenter);
	m_avatar_label->setFrameShape(QFrame::Box);
	m_avatar_label->setText("...");

	m_user_label = new QLabel(this);
	m_user_label->setWordWrap(false);
	QFont user_font = m_user_label->font();
	user_font.setBold(true);
	user_font.setPointSize(user_font.pointSize() + 1);
	m_user_label->setFont(user_font);

	m_score_label = new QLabel(this);
	m_score_label->setWordWrap(false);
	m_score_label->setForegroundRole(QPalette::Mid);

	QVBoxLayout* user_info_layout = new QVBoxLayout();
	user_info_layout->setSpacing(2);
	user_info_layout->addWidget(m_user_label);
	user_info_layout->addWidget(m_score_label);

	card_layout->addWidget(m_avatar_label);
	card_layout->addSpacing(8);
	card_layout->addLayout(user_info_layout);
	card_layout->addStretch();
	main_layout->addWidget(m_user_card);
}

void ra_settings_dialog::add_account_section(QVBoxLayout* main_layout)
{
	main_layout->addWidget(make_section_header(tr("Account"), this));

	m_username_label = new QLabel(tr("Username:"), this);
	m_username = new QLineEdit(this);
	m_username->setText(QString::fromStdString(g_cfg_ra.username.get()));
	m_username->setPlaceholderText(tr("Username"));

	m_password_label = new QLabel(tr("Password:"), this);
	m_password = new QLineEdit(this);
	m_password->setEchoMode(QLineEdit::Password);
	m_password->setPlaceholderText(tr("Password"));

	m_login_button = new QPushButton(tr("Login"), this);
	m_logout_button = new QPushButton(tr("Logout"), this);

	main_layout->addWidget(m_username_label);
	main_layout->addWidget(m_username);
	main_layout->addWidget(m_password_label);
	main_layout->addWidget(m_password);
	main_layout->addWidget(m_login_button);
	main_layout->addWidget(m_logout_button);
}

void ra_settings_dialog::add_behavior_section(QVBoxLayout* main_layout)
{
	main_layout->addWidget(make_section_header(tr("Behavior Settings"), this));

	m_hardcore = new QCheckBox(tr("Hardcore Mode"), this);
	m_unofficial = new QCheckBox(tr("Unofficial Achievements"), this);
	m_encore = new QCheckBox(tr("Encore Mode"), this);
	m_spectator = new QCheckBox(tr("Spectator Mode"), this);
	m_native_trophies = new QCheckBox(tr("Enable Native PS3 Trophies"), this);

	m_hardcore->setChecked(g_cfg_ra.hardcore.get());
	m_unofficial->setChecked(g_cfg_ra.unofficial.get());
	m_encore->setChecked(g_cfg_ra.encore.get());
	m_spectator->setChecked(g_cfg_ra.spectator.get());
	m_native_trophies->setChecked(g_cfg_ra.native_trophies.get());

	m_hardcore->setToolTip(tr(
		"Enables Hardcore Mode.\n\n"
		"In Hardcore Mode, features that give an advantage over console players are disabled:\n"
		"  - Loading save states\n"
		"  - Cheat patches\n\n"
		"Leaderboards require Hardcore Mode. RA rankings also emphasize Hardcore points.\n\n"
		"Enabling while a game is running will restart the game.\n"
		"Disabling takes effect immediately. No restart required."));
	m_unofficial->setToolTip(tr(
		"Enables Unofficial Achievements.\n\n"
		"Unofficial achievements are optional or unfinished achievements not yet approved by RetroAchievements.\n"
		"Useful for testing or simply for fun.\n\n"
		"Changing this setting while a game is running will restart the game."));
	m_encore->setToolTip(tr(
		"Enables Encore Mode.\n\n"
		"Re-enables achievements you have already unlocked, so you will be notified again\n"
		"if you meet the unlock conditions. Useful for custom speedrun criteria or practice.\n\n"
		"Changing this setting while a game is running will restart the game."));
	m_spectator->setToolTip(tr(
		"Enables Spectator Mode.\n\n"
		"Achievements and leaderboards are processed and displayed on screen,\n"
		"but no results are submitted to the server.\n\n"
		"Takes effect immediately. No restart required."));
	m_native_trophies->setToolTip(tr(
		"Enables native PS3 trophy unlocking alongside RetroAchievements.\n\n"
		"When enabled, the game will unlock PS3 trophies and show trophy popups\n"
		"as it normally would.\n\n"
		"Disable this if you want RetroAchievements to be your only achievement\n"
		"system: no trophy data will be written and no trophy popups will appear.\n\n"
		"Takes effect immediately. No restart required."));

	main_layout->addWidget(m_hardcore);
	main_layout->addWidget(m_unofficial);
	main_layout->addWidget(m_encore);
	main_layout->addWidget(m_spectator);
	main_layout->addWidget(m_native_trophies);
}

void ra_settings_dialog::add_display_section(QVBoxLayout* main_layout)
{
	main_layout->addWidget(make_section_header(tr("Display Settings"), this));

	m_discord = new QCheckBox(tr("Discord Presence"), this);
	m_leaderboard_trackers = new QCheckBox(tr("Leaderboard Trackers"), this);
	m_challenge_indicators = new QCheckBox(tr("Challenge Indicators"), this);
	m_progress_notifications = new QCheckBox(tr("Progress Notifications"), this);

	m_discord->setChecked(g_cfg_ra.discord.get());
	m_leaderboard_trackers->setChecked(g_cfg_ra.leaderboard_trackers.get());
	m_challenge_indicators->setChecked(g_cfg_ra.challenge_indicators.get());
	m_progress_notifications->setChecked(g_cfg_ra.progress_notifications.get());

	m_discord->setToolTip(tr(
		"Shows RetroAchievements rich presence in your Discord status.\n\n"
		"Requires 'Use Discord Rich Presence' enabled in Configuration > GUI > Discord.\n"
		"Updates when the rich presence text changes.\n\n"
		"Takes effect immediately. No restart required."));
	m_leaderboard_trackers->setToolTip(tr(
		"Shows on-screen leaderboard trackers.\n\n"
		"A tracker appears in the corner while you are competing in a leaderboard,\n"
		"displaying your current score in real time.\n\n"
		"Takes effect immediately. No restart required."));
	m_challenge_indicators->setToolTip(tr(
		"Shows on-screen challenge indicators.\n\n"
		"Challenge badges appear while you are in the process of meeting\n"
		"the conditions for a challenge achievement.\n\n"
		"Takes effect immediately. No restart required."));
	m_progress_notifications->setToolTip(tr(
		"Enables progress notifications.\n\n"
		"Displays a brief popup whenever you make progress on an achievement\n"
		"that tracks an accumulated value (e.g. 60 out of 120).\n\n"
		"Takes effect immediately. No restart required."));

	main_layout->addWidget(m_discord);
	main_layout->addWidget(m_leaderboard_trackers);
	main_layout->addWidget(m_challenge_indicators);
	main_layout->addWidget(m_progress_notifications);
}

void ra_settings_dialog::connect_toggles()
{
	connect(m_hardcore, &QCheckBox::toggled, this, [this](bool checked)
	{
		if (checked && !Emu.IsStopped() && !ra_dialogs::confirm_hardcore_restart(this))
		{
			QSignalBlocker blocker(m_hardcore);
			m_hardcore->setChecked(false);
			return;
		}
		g_cfg_ra.hardcore.set(checked);
		g_cfg_ra.save();
		rpcs3::ra::set_hardcore(checked);
		if (checked && rpcs3::ra::consume_pending_hardcore_restart())
			Emu.Restart(false);
	});
	bind_restart_toggle(this, m_unofficial, g_cfg_ra.unofficial, tr("Unofficial Achievements"), rpcs3::ra::set_unofficial);
	bind_restart_toggle(this, m_encore, g_cfg_ra.encore, tr("Encore Mode"), rpcs3::ra::set_encore);
	connect(m_spectator, &QCheckBox::toggled, this, [this](bool checked)
	{
		g_cfg_ra.spectator.set(checked);
		g_cfg_ra.save();
		rpcs3::ra::set_spectator(checked);
		if (checked && !Emu.IsStopped())
		{
			QMessageBox::information(this,
				tr("Spectator Mode"),
				tr("Spectator Mode is now active.\nAchievements and leaderboards will be processed but not submitted to the server."));
		}
	});
	bind_notice_toggle(this, m_native_trophies, g_cfg_ra.native_trophies, tr("Native PS3 Trophies"),
		tr("Native PS3 trophies are now enabled.\nThe game will write trophy data and show trophy popups."),
		tr("Native PS3 trophies are now disabled.\nTrophy unlocks will be silently accepted without writing data or showing popups."));
	bind_notice_toggle(this, m_discord, g_cfg_ra.discord, tr("Discord Rich Presence"),
		tr("Discord Rich Presence is now enabled.\nYour status will follow the RetroAchievements rich presence."),
		tr("Discord Rich Presence is now disabled."));
	bind_notice_toggle(this, m_leaderboard_trackers, g_cfg_ra.leaderboard_trackers, tr("Leaderboard Trackers"),
		tr("Leaderboard trackers are now enabled."), tr("Leaderboard trackers are now disabled."));
	bind_notice_toggle(this, m_challenge_indicators, g_cfg_ra.challenge_indicators, tr("Challenge Indicators"),
		tr("Challenge indicators are now enabled."), tr("Challenge indicators are now disabled."));
	bind_notice_toggle(this, m_progress_notifications, g_cfg_ra.progress_notifications, tr("Progress Notifications"),
		tr("Progress notifications are now enabled."), tr("Progress notifications are now disabled."));
}

ra_settings_dialog::ra_settings_dialog(QWidget* parent)
	: QDialog(parent)
{
	setWindowTitle(tr("RetroAchievements"));
	setMinimumWidth(380);

	g_cfg_ra.load();

	m_avatar_downloader = new downloader(this);
	connect(m_avatar_downloader, &downloader::signal_download_finished, this, &ra_settings_dialog::on_avatar_downloaded);

	QVBoxLayout* main_layout = new QVBoxLayout(this);
	main_layout->setSpacing(6);

	add_user_card(main_layout);
	main_layout->addWidget(make_separator(this));

	add_account_section(main_layout);
	main_layout->addWidget(make_separator(this));

	add_behavior_section(main_layout);
	main_layout->addWidget(make_separator(this));

	add_display_section(main_layout);
	main_layout->addWidget(make_separator(this));

	QDialogButtonBox* button_box = new QDialogButtonBox(QDialogButtonBox::Close, this);
	main_layout->addWidget(button_box);

	setLayout(main_layout);

	connect(m_login_button, &QPushButton::clicked, this, &ra_settings_dialog::on_login);
	connect(m_logout_button, &QPushButton::clicked, this, &ra_settings_dialog::on_logout);
	connect(button_box, &QDialogButtonBox::rejected, this, &ra_settings_dialog::close);

	connect_toggles();
	update_ui_state();
}

void ra_settings_dialog::on_login()
{
	const std::string username = m_username->text().toStdString();
	const std::string password = m_password->text().toStdString();

	if (username.empty() || password.empty())
		return;

	m_login_button->setEnabled(false);

	// The login callback can come from a background thread.
	rpcs3::ra::login(username, password, [this, username](bool success)
	{
		QMetaObject::invokeMethod(this, [this, username, success]()
		{
			if (success)
			{
				g_cfg_ra.username.set(username);
				g_cfg_ra.token.set(rpcs3::ra::get_token());
				g_cfg_ra.save();
			}
			update_ui_state();
		},
		Qt::QueuedConnection);
	});
}

void ra_settings_dialog::on_logout()
{
	rpcs3::ra::logout();
	g_cfg_ra.token.set("");
	g_cfg_ra.save();
	m_password->clear();
	m_avatar_user.clear();
	update_ui_state();
}

void ra_settings_dialog::fetch_avatar(const QString& username)
{
	if (m_avatar_user == username)
	{
		return;
	}

	m_avatar_user = username;
	m_avatar_label->setText("...");
	m_avatar_downloader->start(QString("https://media.retroachievements.org/UserPic/%1.png").arg(username).toStdString(), true, false, true);
}

void ra_settings_dialog::on_avatar_downloaded(const QByteArray& data)
{
	QPixmap pixmap;
	if (pixmap.loadFromData(data))
		m_avatar_label->setPixmap(pixmap.scaled(avatar_size, avatar_size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void ra_settings_dialog::update_ui_state()
{
	const bool logged_in = rpcs3::ra::is_logged_in();

	m_user_card->setVisible(logged_in);
	if (logged_in)
	{
		const QString username = QString::fromStdString(g_cfg_ra.username.get());
		m_user_label->setText(username);
		m_score_label->setText(tr("%1 points").arg(rpcs3::ra::get_user_score()));
		fetch_avatar(username);
	}

	m_username_label->setVisible(!logged_in);
	m_username->setVisible(!logged_in);

	m_password_label->setVisible(!logged_in);
	m_password->setVisible(!logged_in);

	m_login_button->setVisible(!logged_in);
	m_login_button->setEnabled(true);

	m_logout_button->setVisible(logged_in);
}

#endif
