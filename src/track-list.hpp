#pragma once

#include <string>
#include <vector>

/** Une piste et ses sources audio OBS, désignées par leur identifiant (UUID). */
struct Track {
	std::string id;
	std::string name;
	std::vector<std::string> sources;
};

/** Les pistes créées par le streamer, dans l'ordre d'affichage. */
class TrackList {
public:
	/** Maximum technique. La limite de l'offre du streamer est vérifiée par le serveur. */
	static constexpr size_t MAX_TRACKS = 8;

	/** Renvoie false si la limite est atteinte, ou si le nom est vide ou l'identifiant déjà pris. */
	bool add(const std::string &id, const std::string &name);
	bool rename(const std::string &id, const std::string &name);
	/** Ses sources ne sont plus rangées. */
	void remove(const std::string &id);
	/** Place la piste à cette position. */
	void move(const std::string &id, size_t position);
	/** La source quitte sa piste précédente. Un identifiant de piste vide la retire. */
	void assign(const std::string &source, const std::string &trackId);

	const std::vector<Track> &tracks() const { return list; }

	/** Vrai si la source est dans une piste. Sinon, son son part dans la première. */
	bool isAssigned(const std::string &source) const;

private:
	Track *find(const std::string &id);

	std::vector<Track> list;
};
