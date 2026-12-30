#include "session.hpp"
#include "settings-dialog.hpp"
#include "settings.hpp"

#include <QAction>
#include <QMessageBox>
#include <future>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>
#include <util/platform.h>
#include <util/util.hpp>

OBS_DECLARE_MODULE()

static std::unique_ptr<Session> session;

static BPtr<char> settingsPath()
{
	return obs_module_config_path("config.json");
}

static void startSession()
{
	session.reset();
	Settings settings = loadSettings(settingsPath());
	if (settings.key.empty())
		return;
	if (settings.trackList.tracks().empty()) {
		obs_log(LOG_WARNING, "Pistes non envoyées : aucune piste n'a été créée.");
		return;
	}
	if (!Capture::isSupported()) {
		obs_log(LOG_WARNING, "Pistes non envoyées : le son d'OBS doit être en stéréo ou en mono.");
		return;
	}
	const OBSOutputAutoRelease output = obs_frontend_get_streaming_output();
	// La piste envoyée à Twitch se choisit dans les réglages avancés d'OBS. Emprunté : rien à libérer.
	const obs_encoder_t *encoder = output ? obs_output_get_audio_encoder(output, 0) : nullptr;
	if (!encoder)
		return;
	session = std::make_unique<Session>(STREAMMIX_SERVER_URL, settings.key, std::move(settings.trackList),
					    obs_encoder_get_mixer_index(encoder));
}

static std::string describeStatus()
{
	if (!obs_frontend_streaming_active())
		return "l'envoi commencera avec ton stream";
	return session ? session->status() : "rien n'est envoyé, vérifie ta clé";
}

static void openSettings()
{
	std::vector<AudioSource> sources;
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			if (Capture::isAudioSource(source))
				static_cast<std::vector<AudioSource> *>(param)->push_back(
					{obs_source_get_uuid(source), obs_source_get_name(source)});
			return true;
		},
		&sources);

	auto *window = static_cast<QWidget *>(obs_frontend_get_main_window());
	Settings settings = loadSettings(settingsPath());
	std::atomic<int> limit{0};
	HttpTransport transport(STREAMMIX_SERVER_URL, settings.key);
	std::future<void> request;
	if (!settings.key.empty())
		// À part : la fenêtre s'ouvre sans attendre le serveur.
		request = std::async(std::launch::async, [&] {
			limit = Publisher::fetchTrackLimit([&](const Request &r) { return transport.send(r); });
		});
	SettingsDialog dialog(
		std::move(settings), std::move(sources), STREAMMIX_SERVER_URL, describeStatus,
		[&limit] { return limit.load(); }, window);
	const int result = dialog.exec();
	transport.cancel();
	if (result != QDialog::Accepted)
		return;

	BPtr<char> directory = obs_module_config_path("");
	os_mkdirs(directory);
	if (!saveSettings(dialog.settings(), settingsPath())) {
		QMessageBox::warning(window, "StreamMix", "Tes réglages n'ont pas pu être enregistrés.");
		return;
	}
	// En plein stream, repartir avec les nouvelles pistes. Twitch n'est pas concerné.
	if (obs_frontend_streaming_active())
		startSession();
}

static void onFrontendEvent(obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		startSession();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		// Sans attendre la requête en cours, qui bloquerait la fenêtre d'OBS.
		if (session)
			session->stop();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		session.reset();
		break;
	default:
		break;
	}
}

bool obs_module_load(void)
{
	obs_frontend_add_event_callback(onFrontendEvent, nullptr);
	auto *action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("StreamMix"));
	QObject::connect(action, &QAction::triggered, openSettings);
	obs_log(LOG_INFO, "Plugin chargé (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onFrontendEvent, nullptr);
	session.reset();
}
