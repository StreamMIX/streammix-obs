#pragma once

#include "track-list.hpp"

#include <string>

struct Settings {
	/** Clé de publication : jamais journalisée, masquée dans la fenêtre. */
	std::string key;
	TrackList trackList;
};

/** Sans fichier, renvoie les pistes proposées au départ. */
Settings loadSettings(const char *path);
/** Renvoie false si le fichier n'a pas pu être écrit. */
bool saveSettings(const Settings &settings, const char *path);
