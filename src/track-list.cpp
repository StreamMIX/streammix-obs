#include "track-list.hpp"

#include <algorithm>

static bool isBlank(const std::string &name)
{
	return name.find_first_not_of(" \t\r\n") == std::string::npos;
}

static bool contains(const std::vector<std::string> &list, const std::string &value)
{
	return std::find(list.begin(), list.end(), value) != list.end();
}

Track *TrackList::find(const std::string &id)
{
	auto it = std::find_if(list.begin(), list.end(), [&](const Track &track) { return track.id == id; });
	return it == list.end() ? nullptr : &*it;
}

bool TrackList::add(const std::string &id, const std::string &name)
{
	if (list.size() >= MAX_TRACKS)
		return false;
	if (isBlank(name) || id.empty() || find(id))
		return false;
	list.push_back({id, name, {}});
	return true;
}

bool TrackList::rename(const std::string &id, const std::string &name)
{
	Track *track = find(id);
	if (!track || isBlank(name))
		return false;
	track->name = name;
	return true;
}

void TrackList::remove(const std::string &id)
{
	list.erase(std::remove_if(list.begin(), list.end(), [&](const Track &track) { return track.id == id; }),
		   list.end());
}

void TrackList::move(const std::string &id, size_t position)
{
	const Track *found = find(id);
	if (!found)
		return;
	Track track = *found;
	remove(id);
	list.insert(list.begin() + std::min(position, list.size()), std::move(track));
}

void TrackList::assign(const std::string &source, const std::string &trackId)
{
	for (Track &track : list) {
		auto &sources = track.sources;
		sources.erase(std::remove(sources.begin(), sources.end(), source), sources.end());
	}
	if (Track *track = find(trackId))
		track->sources.push_back(source);
}

bool TrackList::isAssigned(const std::string &source) const
{
	return std::any_of(list.begin(), list.end(),
			   [&](const Track &track) { return contains(track.sources, source); });
}
