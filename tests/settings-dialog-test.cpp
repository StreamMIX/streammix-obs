// Vraie fenêtre Qt, sans OBS.

#include "settings-dialog.hpp"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

static const std::string KEY = "smx_" + std::string(43, 'a');

static Settings start()
{
	Settings settings;
	settings.trackList.add("voix", "Voix");
	settings.trackList.add("musique", "Musique");
	settings.trackList.add("jeu", "Jeu");
	settings.trackList.assign("1", "voix");
	// Source d'une autre collection de scènes, absente de la fenêtre.
	settings.trackList.assign("absente", "jeu");
	return settings;
}

struct Window {
	int limit = 0;
	SettingsDialog dialog{start(),
			      {{"1", "Micro"}, {"2", "Spotify"}, {"3", "<b>Alertes</b>"}},
			      "http://localhost:8787",
			      [] { return std::string("test"); },
			      [this] { return limit; }};
	QListWidget *tracks = dialog.findChild<QListWidget *>("tracks");
	QTableWidget *sources = dialog.findChild<QTableWidget *>("sources");
	QLabel *warning = dialog.findChild<QLabel *>("warning");

	/** Réponse du serveur, sans attendre le minuteur. */
	void receive(int maxTracks)
	{
		limit = maxTracks;
		auto *timer = dialog.findChild<QTimer *>("refresh");
		timer->setInterval(0);
		QApplication::processEvents();
		timer->setInterval(1000);
	}
	void click(const char *name) { button(name)->click(); }
	QPushButton *button(const char *name) { return dialog.findChild<QPushButton *>(name); }
	void choose(int row, int index)
	{
		auto *choice = static_cast<QComboBox *>(sources->cellWidget(row, 1));
		choice->setCurrentIndex(index);
		emit choice->activated(index);
	}
	std::vector<std::string> names() const
	{
		std::vector<std::string> result;
		for (const Track &track : dialog.settings().trackList.tracks())
			result.push_back(track.name);
		return result;
	}
};
using Names = std::vector<std::string>;

TEST_CASE("Ajouter, renommer, ordonner et supprimer des pistes")
{
	Window window;
	window.click("add");
	window.tracks->item(3)->setText("  Discord  ");
	CHECK(window.names() == Names{"Voix", "Musique", "Jeu", "Discord"});
	window.tracks->item(3)->setText("   ");
	CHECK(window.tracks->item(3)->text() == "Discord");
	window.tracks->item(3)->setText(QString(60, 'x'));
	CHECK(window.names()[3].size() == 40);
	window.click("up");
	CHECK(window.names()[2].size() == 40);
	window.click("remove");
	CHECK(window.names() == Names{"Voix", "Musique", "Jeu"});
	window.tracks->setCurrentRow(0);
	CHECK_FALSE(window.button("up")->isEnabled());
	window.click("down");
	CHECK(window.names() == Names{"Musique", "Voix", "Jeu"});
}

TEST_CASE("Au moins une piste, et 8 au maximum")
{
	Window window;
	for (int i = 0; i < 5; i++)
		window.click("add");
	CHECK(window.names().size() == 8);
	CHECK_FALSE(window.button("add")->isEnabled());
	for (int i = 0; i < 7; i++)
		window.click("remove");
	CHECK(window.names().size() == 1);
	CHECK_FALSE(window.button("remove")->isEnabled());
}

TEST_CASE("Limite du compte : affichée, et ajout bloqué sans rien supprimer")
{
	Window window;
	auto *text = window.dialog.findChild<QLabel *>("limit");
	CHECK(text->isHidden());
	window.click("add");
	window.click("add");

	window.receive(3);
	CHECK(text->text().contains("3 pistes au maximum. Supprimes-en 2"));
	CHECK(window.names().size() == 5);
	CHECK_FALSE(window.button("add")->isEnabled());
	window.click("remove");
	window.click("remove");
	CHECK(text->text() == "Ton compte permet 3 pistes au maximum.");
	CHECK_FALSE(window.button("add")->isEnabled());

	window.receive(8);
	CHECK(window.button("add")->isEnabled());
}

TEST_CASE("Ranger les sources, et signaler celles qui ne le sont pas")
{
	Window window;
	CHECK(window.warning->text().contains("« Voix »"));
	CHECK(window.warning->text().contains("« Spotify »"));
	CHECK_FALSE(window.warning->text().contains("« Micro »"));
	CHECK(window.warning->textFormat() == Qt::PlainText);

	window.choose(1, 2);
	window.choose(2, 3);
	CHECK(window.warning->isHidden());
	const auto &tracks = window.dialog.settings().trackList.tracks();
	CHECK(tracks[1].sources == Names{"2"});
	CHECK(tracks[2].sources == Names{"absente", "3"});

	// Supprimer une piste libère ses sources, et le signale.
	window.tracks->setCurrentRow(1);
	window.click("remove");
	CHECK_FALSE(window.warning->isHidden());
	CHECK(window.warning->text().contains("« Spotify »"));
}

TEST_CASE("La clé est masquée, et refusée si elle est incomplète")
{
	Window window;
	auto *key = window.dialog.findChild<QLineEdit *>("key");
	auto *error = window.dialog.findChild<QLabel *>("keyError");
	CHECK(key->echoMode() == QLineEdit::Password);

	key->setText("smx_trop-courte");
	window.dialog.accept();
	CHECK_FALSE(error->isHidden());
	CHECK(window.dialog.result() != QDialog::Accepted);

	key->setText(QString::fromStdString(" " + KEY + "\n"));
	window.dialog.accept();
	CHECK(window.dialog.result() == QDialog::Accepted);
	CHECK(window.dialog.settings().key == KEY);
}

int main(int argc, char *argv[])
{
	QApplication app(argc, argv);
	// Pour regarder la fenêtre sans lancer OBS.
	if (const QString path = qEnvironmentVariable("STREAMMIX_CAPTURE"); !path.isEmpty()) {
		Window window;
		window.click("add");
		window.receive(3);
		return window.dialog.grab().save(path) ? 0 : 1;
	}
	return Catch::Session().run(argc, argv);
}
