#include "settings.hpp"

#include <obs.hpp>

static Settings defaultSettings()
{
	Settings settings;
	settings.trackList.add("voix", "Voix");
	settings.trackList.add("musique", "Musique");
	settings.trackList.add("jeu", "Jeu");
	return settings;
}

Settings loadSettings(const char *path)
{
	const OBSDataAutoRelease data = obs_data_create_from_json_file_safe(path, "bak");
	if (!data)
		return defaultSettings();

	Settings settings;
	settings.key = obs_data_get_string(data, "key");
	const OBSDataArrayAutoRelease tracks = obs_data_get_array(data, "tracks");
	for (size_t i = 0; i < obs_data_array_count(tracks); i++) {
		const OBSDataAutoRelease track = obs_data_array_item(tracks, i);
		const char *id = obs_data_get_string(track, "id");
		if (!settings.trackList.add(id, obs_data_get_string(track, "name")))
			continue;
		const OBSDataArrayAutoRelease sources = obs_data_get_array(track, "sources");
		for (size_t j = 0; j < obs_data_array_count(sources); j++) {
			const OBSDataAutoRelease source = obs_data_array_item(sources, j);
			settings.trackList.assign(obs_data_get_string(source, "uuid"), id);
		}
	}
	return settings;
}

bool saveSettings(const Settings &settings, const char *path)
{
	const OBSDataAutoRelease data = obs_data_create();
	obs_data_set_string(data, "key", settings.key.c_str());
	const OBSDataArrayAutoRelease tracks = obs_data_array_create();
	for (const Track &track : settings.trackList.tracks()) {
		const OBSDataAutoRelease item = obs_data_create();
		obs_data_set_string(item, "id", track.id.c_str());
		obs_data_set_string(item, "name", track.name.c_str());
		const OBSDataArrayAutoRelease sources = obs_data_array_create();
		for (const std::string &uuid : track.sources) {
			const OBSDataAutoRelease source = obs_data_create();
			obs_data_set_string(source, "uuid", uuid.c_str());
			obs_data_array_push_back(sources, source);
		}
		obs_data_set_array(item, "sources", sources);
		obs_data_array_push_back(tracks, item);
	}
	obs_data_set_array(data, "tracks", tracks);
	return obs_data_save_json_safe(data, path, "tmp", "bak");
}
