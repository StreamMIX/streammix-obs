#include "settings.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <process.h>

TEST_CASE("Réglages : pistes de départ, puis relecture à l'identique")
{
	// Les tests se lancent en parallèle : un fichier par processus.
	const std::string path =
		(std::filesystem::temp_directory_path() / ("streammix-" + std::to_string(_getpid()) + ".json")).string();
	Settings settings = loadSettings(path.c_str());
	CHECK(settings.key.empty());
	REQUIRE(settings.trackList.tracks().size() == 3);
	CHECK(settings.trackList.tracks()[0].name == "Voix");
	CHECK(settings.trackList.tracks()[1].name == "Musique");
	CHECK(settings.trackList.tracks()[2].name == "Jeu");

	settings.key = "smx_test";
	settings.trackList.rename("jeu", "Jeu « été » \"1\"");
	settings.trackList.move("jeu", 0);
	settings.trackList.assign("source-1", "jeu");
	settings.trackList.assign("source-2", "jeu");
	settings.trackList.assign("source-3", "voix");
	REQUIRE(saveSettings(settings, path.c_str()));

	const Settings loaded = loadSettings(path.c_str());
	CHECK(loaded.key == settings.key);
	REQUIRE(loaded.trackList.tracks().size() == 3);
	for (size_t i = 0; i < 3; i++) {
		const Track &expected = settings.trackList.tracks()[i];
		const Track &track = loaded.trackList.tracks()[i];
		CHECK(track.id == expected.id);
		CHECK(track.name == expected.name);
		CHECK(track.sources == expected.sources);
	}
	std::filesystem::remove(path);
}
