#include "track-list.hpp"

#include <catch2/catch_test_macros.hpp>

using Names = std::vector<std::string>;

static Names names(const std::vector<Track> &tracks)
{
	Names result;
	for (const Track &track : tracks)
		result.push_back(track.name);
	return result;
}

static TrackList voiceAndGame()
{
	TrackList list;
	REQUIRE(list.add("a", "Voix"));
	REQUIRE(list.add("b", "Jeu"));
	return list;
}

TEST_CASE("Le streamer crée, renomme, ordonne et supprime ses pistes")
{
	TrackList list = voiceAndGame();
	REQUIRE(list.add("c", "Musique"));
	list.move("c", 0);
	CHECK(names(list.tracks()) == Names{"Musique", "Voix", "Jeu"});
	list.move("c", 99);
	CHECK(names(list.tracks()) == Names{"Voix", "Jeu", "Musique"});
	CHECK(list.rename("a", "Micro"));
	list.remove("b");
	CHECK(names(list.tracks()) == Names{"Micro", "Musique"});
}

TEST_CASE("Noms et identifiants invalides refusés")
{
	TrackList list = voiceAndGame();
	CHECK_FALSE(list.add("c", ""));
	CHECK_FALSE(list.add("c", "  \t"));
	CHECK_FALSE(list.add("", "Musique"));
	CHECK_FALSE(list.add("a", "Musique"));
	CHECK_FALSE(list.rename("a", " "));
	CHECK_FALSE(list.rename("absente", "Musique"));
	CHECK(names(list.tracks()) == Names{"Voix", "Jeu"});
}

TEST_CASE("Une source appartient à une seule piste")
{
	TrackList list = voiceAndGame();
	list.assign("micro", "a");
	list.assign("micro", "a");
	CHECK(list.tracks()[0].sources == Names{"micro"});
	list.assign("micro", "b");
	CHECK(list.tracks()[0].sources.empty());
	CHECK(list.tracks()[1].sources == Names{"micro"});
	list.assign("micro", "");
	CHECK(list.tracks()[1].sources.empty());
}

TEST_CASE("Reconnaît les sources non rangées")
{
	TrackList list = voiceAndGame();
	list.assign("micro", "a");
	CHECK(list.isAssigned("micro"));
	CHECK_FALSE(list.isAssigned("alertes"));
	// Les sources d'une piste supprimée ne sont plus rangées.
	list.remove("a");
	CHECK_FALSE(list.isAssigned("micro"));
}

TEST_CASE("Jamais plus de 8 pistes")
{
	TrackList list;
	for (int i = 0; i < 8; i++)
		CHECK(list.add(std::to_string(i), "Piste"));
	CHECK_FALSE(list.add("8", "Piste"));
}
