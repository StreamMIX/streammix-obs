#pragma once

#include "settings.hpp"

#include <QDialog>
#include <functional>
#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;

struct AudioSource {
	std::string uuid;
	std::string name;
};

/** Fenêtre du streamer : sa clé, ses pistes et les sources de chacune. Ne dépend pas d'OBS. */
class SettingsDialog : public QDialog {
public:
	/**
	 * Relus régulièrement : `status`, l'état de l'envoi, et `limit`, le nombre de pistes permis par
	 * le serveur, ou 0 tant qu'il est inconnu.
	 */
	SettingsDialog(Settings settings, std::vector<AudioSource> sources, const std::string &siteUrl,
		       std::function<std::string()> status, std::function<int()> limit, QWidget *parent = nullptr);

	const Settings &settings() const { return current; }

	/** Ne ferme la fenêtre que si la clé a la bonne forme. */
	void accept() override;

private:
	QWidget *createTracks();
	QWidget *createSources();
	void addTrack();
	void removeTrack();
	void moveTrack(int offset);
	void showTracks(int selected);
	void showSources();
	void updateButtons();
	void updateWarning();
	void updateLimit();

	Settings current;
	const std::vector<AudioSource> sources;
	const std::function<int()> limit;

	QLineEdit *key;
	QLabel *keyError;
	QListWidget *trackView;
	QPushButton *add;
	QPushButton *rename;
	QPushButton *remove;
	QPushButton *up;
	QPushButton *down;
	QTableWidget *sourceView;
	QLabel *warning;
	QLabel *limitView;
};
