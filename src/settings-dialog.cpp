#include "settings-dialog.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

/** Limite du serveur. */
static constexpr int MAX_NAME = 40;

static QLabel *createText(const QString &text)
{
	auto *label = new QLabel(text);
	label->setWordWrap(true);
	return label;
}

SettingsDialog::SettingsDialog(Settings settings, std::vector<AudioSource> audioSources, const std::string &siteUrl,
			       std::function<std::string()> status, std::function<int()> trackLimit, QWidget *parent)
	: QDialog(parent),
	  current(std::move(settings)),
	  sources(std::move(audioSources)),
	  limit(std::move(trackLimit))
{
	setWindowTitle("StreamMix");
	resize(720, 520);

	key = new QLineEdit(QString::fromStdString(current.key));
	key->setObjectName("key");
	key->setEchoMode(QLineEdit::Password);
	key->setPlaceholderText("Colle ici la clé créée sur le site");
	auto *keyLabel = new QLabel("&Clé de publication");
	keyLabel->setBuddy(key);
	auto *site = new QLabel(
		QString("<a href=\"%1/compte\">Créer ma clé sur le site</a>").arg(QString::fromStdString(siteUrl)));
	site->setOpenExternalLinks(true);
	site->setTextInteractionFlags(Qt::TextBrowserInteraction | Qt::LinksAccessibleByKeyboard);
	keyError = createText("⚠ Cette clé n'est pas valide. Copie-la en entier depuis le site.");
	keyError->setObjectName("keyError");
	keyError->hide();
	connect(key, &QLineEdit::textEdited, keyError, &QLabel::hide);

	auto *keyRow = new QHBoxLayout;
	keyRow->addWidget(keyLabel);
	keyRow->addWidget(key, 1);
	keyRow->addWidget(site);

	auto *columns = new QHBoxLayout;
	columns->addWidget(createTracks(), 2);
	columns->addWidget(createSources(), 3);

	warning = createText("");
	warning->setObjectName("warning");

	auto *statusView = createText("");
	statusView->setObjectName("status");
	// Peut contenir un message du serveur.
	statusView->setTextFormat(Qt::PlainText);
	const auto showStatus = [statusView, status = std::move(status)] {
		statusView->setText("État : " + QString::fromStdString(status()));
	};
	showStatus();
	auto *timer = new QTimer(this);
	timer->setObjectName("refresh");
	connect(timer, &QTimer::timeout, this, showStatus);
	connect(timer, &QTimer::timeout, this, &SettingsDialog::updateButtons);
	timer->start(1000);

	auto *buttons = new QDialogButtonBox;
	buttons->addButton("Enregistrer", QDialogButtonBox::AcceptRole);
	buttons->addButton("Annuler", QDialogButtonBox::RejectRole);
	connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);

	auto *layout = new QVBoxLayout(this);
	layout->addLayout(keyRow);
	layout->addWidget(keyError);
	layout->addLayout(columns, 1);
	layout->addWidget(warning);
	layout->addWidget(statusView);
	layout->addWidget(buttons);

	showTracks(0);
}

QWidget *SettingsDialog::createTracks()
{
	trackView = new QListWidget;
	trackView->setObjectName("tracks");
	trackView->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
	connect(trackView, &QListWidget::currentRowChanged, this, &SettingsDialog::updateButtons);
	connect(trackView, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
		const int row = trackView->row(item);
		const std::string id = current.trackList.tracks()[row].id;
		current.trackList.rename(id, item->text().trimmed().left(MAX_NAME).toStdString());
		// Un nom vide est refusé : l'ancien réapparaît.
		const QSignalBlocker blocker(trackView);
		item->setText(QString::fromStdString(current.trackList.tracks()[row].name));
		showSources();
	});

	const auto createButton = [this](const char *name, const char *text, auto onClick) {
		auto *button = new QPushButton(text);
		button->setObjectName(name);
		button->setAutoDefault(false);
		connect(button, &QPushButton::clicked, this, onClick);
		return button;
	};
	add = createButton("add", "Ajouter", [this] { addTrack(); });
	rename = createButton("rename", "Renommer", [this] { trackView->editItem(trackView->currentItem()); });
	remove = createButton("remove", "Supprimer", [this] { removeTrack(); });
	up = createButton("up", "Monter", [this] { moveTrack(-1); });
	down = createButton("down", "Descendre", [this] { moveTrack(1); });

	auto *edit = new QHBoxLayout;
	edit->addWidget(add);
	edit->addWidget(rename);
	edit->addWidget(remove);
	auto *order = new QHBoxLayout;
	order->addWidget(up);
	order->addWidget(down);
	order->addStretch();

	limitView = createText("");
	limitView->setObjectName("limit");

	auto *title = new QLabel("&Pistes, dans l'ordre affiché aux viewers");
	title->setBuddy(trackView);
	auto *widget = new QWidget;
	auto *layout = new QVBoxLayout(widget);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(title);
	layout->addWidget(trackView, 1);
	layout->addLayout(edit);
	layout->addLayout(order);
	layout->addWidget(limitView);
	return widget;
}

QWidget *SettingsDialog::createSources()
{
	sourceView = new QTableWidget(int(sources.size()), 2);
	sourceView->setObjectName("sources");
	sourceView->setHorizontalHeaderLabels({"Source OBS", "Piste"});
	sourceView->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	sourceView->verticalHeader()->hide();
	sourceView->setSelectionMode(QAbstractItemView::NoSelection);
	sourceView->setEditTriggers(QAbstractItemView::NoEditTriggers);
	// Tab passe d'une liste déroulante à l'autre, puis sort du tableau.
	sourceView->setFocusPolicy(Qt::NoFocus);

	for (int row = 0; row < int(sources.size()); row++) {
		const QString name = QString::fromStdString(sources[row].name);
		sourceView->setItem(row, 0, new QTableWidgetItem(name));
		auto *choice = new QComboBox;
		choice->setAccessibleName("Piste de " + name);
		connect(choice, &QComboBox::activated, this, [this, row, choice] {
			current.trackList.assign(sources[row].uuid, choice->currentData().toString().toStdString());
			updateWarning();
		});
		sourceView->setCellWidget(row, 1, choice);
	}
	sourceView->resizeRowsToContents();

	auto *widget = new QWidget;
	auto *layout = new QVBoxLayout(widget);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(new QLabel("Choisis la piste de chaque source"));
	layout->addWidget(sourceView, 1);
	return widget;
}

void SettingsDialog::addTrack()
{
	const std::string id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
	if (!current.trackList.add(id, "Nouvelle piste"))
		return;
	showTracks(int(current.trackList.tracks().size()) - 1);
	trackView->editItem(trackView->currentItem());
}

void SettingsDialog::removeTrack()
{
	const int row = trackView->currentRow();
	const std::string id = current.trackList.tracks()[row].id;
	current.trackList.remove(id);
	showTracks(std::min(row, int(current.trackList.tracks().size()) - 1));
}

void SettingsDialog::moveTrack(int offset)
{
	const int row = trackView->currentRow() + offset;
	const std::string id = current.trackList.tracks()[trackView->currentRow()].id;
	current.trackList.move(id, size_t(row));
	showTracks(row);
}

void SettingsDialog::showTracks(int selected)
{
	{
		const QSignalBlocker blocker(trackView);
		trackView->clear();
		for (const Track &track : current.trackList.tracks()) {
			auto *item = new QListWidgetItem(QString::fromStdString(track.name), trackView);
			item->setFlags(item->flags() | Qt::ItemIsEditable);
		}
		trackView->setCurrentRow(selected);
	}
	updateButtons();
	showSources();
}

void SettingsDialog::showSources()
{
	const std::vector<Track> &tracks = current.trackList.tracks();
	for (int row = 0; row < int(sources.size()); row++) {
		auto *choice = static_cast<QComboBox *>(sourceView->cellWidget(row, 1));
		choice->clear();
		choice->addItem("Non rangée", QString());
		for (const Track &track : tracks) {
			choice->addItem(QString::fromStdString(track.name), QString::fromStdString(track.id));
			if (std::count(track.sources.begin(), track.sources.end(), sources[row].uuid))
				choice->setCurrentIndex(choice->count() - 1);
		}
	}
	updateWarning();
}

void SettingsDialog::updateButtons()
{
	const int row = trackView->currentRow();
	const int count = trackView->count();
	const int allowed = limit();
	add->setEnabled(size_t(count) < TrackList::MAX_TRACKS && (allowed == 0 || count < allowed));
	rename->setEnabled(row >= 0);
	// Il faut au moins une piste pour recevoir le son.
	remove->setEnabled(row >= 0 && count > 1);
	up->setEnabled(row > 0);
	down->setEnabled(row >= 0 && row < count - 1);
	updateLimit();
}

void SettingsDialog::updateLimit()
{
	const int allowed = limit();
	const int extra = trackView->count() - allowed;
	limitView->setVisible(allowed > 0);
	limitView->setText(extra > 0 ? QString("⚠ Ton compte permet %1 pistes au maximum. Supprimes-en %2, sinon "
					       "elles seront refusées à ton prochain stream.")
					       .arg(allowed)
					       .arg(extra)
				     : QString("Ton compte permet %1 pistes au maximum.").arg(allowed));
}

void SettingsDialog::updateWarning()
{
	QStringList names;
	for (const AudioSource &source : sources)
		if (!current.trackList.isAssigned(source.uuid))
			names += "« " + QString::fromStdString(source.name) + " »";
	const std::vector<Track> &tracks = current.trackList.tracks();
	warning->setVisible(!names.isEmpty() && !tracks.empty());
	if (!tracks.empty())
		warning->setText("⚠ Sources non rangées, envoyées dans la première piste (« " +
				 QString::fromStdString(tracks[0].name) + " ») : " + names.join(", ") + ".");
	// Un nom de source ne doit pas être lu comme du HTML.
	warning->setTextFormat(Qt::PlainText);
}

void SettingsDialog::accept()
{
	static const QRegularExpression valid("^(smx_[A-Za-z0-9_-]{43})?$");
	const QString text = key->text().trimmed();
	if (!valid.match(text).hasMatch()) {
		keyError->show();
		key->setFocus();
		return;
	}
	current.key = text.toStdString();
	QDialog::accept();
}
