#pragma once
#include <QDialog>

class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class downloader;
class QPushButton;
class QVBoxLayout;

class ra_settings_dialog : public QDialog
{
	Q_OBJECT

public:
	explicit ra_settings_dialog(QWidget* parent = nullptr);

private Q_SLOTS:
	void on_login();
	void on_logout();
	void update_ui_state();
	void on_avatar_downloaded(const QByteArray& data);

private:
	void add_user_card(QVBoxLayout* main_layout);
	void add_account_section(QVBoxLayout* main_layout);
	void add_behavior_section(QVBoxLayout* main_layout);
	void add_display_section(QVBoxLayout* main_layout);
	void connect_toggles();
	void fetch_avatar(const QString& username);

	QFrame* m_user_card = nullptr;
	QLabel* m_avatar_label = nullptr;
	QLabel* m_user_label = nullptr;
	QLabel* m_score_label = nullptr;

	QLabel* m_username_label = nullptr;
	QLabel* m_password_label = nullptr;
	QLineEdit* m_username = nullptr;
	QLineEdit* m_password = nullptr;
	QPushButton* m_login_button = nullptr;
	QPushButton* m_logout_button = nullptr;

	QCheckBox* m_hardcore = nullptr;
	QCheckBox* m_unofficial = nullptr;
	QCheckBox* m_encore = nullptr;
	QCheckBox* m_spectator = nullptr;
	QCheckBox* m_native_trophies = nullptr;

	QCheckBox* m_discord = nullptr;
	QCheckBox* m_leaderboard_trackers = nullptr;
	QCheckBox* m_challenge_indicators = nullptr;
	QCheckBox* m_progress_notifications = nullptr;

	downloader* m_avatar_downloader = nullptr;
	QString m_avatar_user;
};
