#pragma once

#include "publisher.hpp"

#include <atomic>
#include <memory>
#include <string>

/** Envoie les requêtes du plugin avec libcurl. À utiliser depuis un seul thread. */
class HttpTransport {
public:
	/** `key` n'est jamais journalisée. */
	HttpTransport(std::string baseUrl, const std::string &key);
	~HttpTransport();

	Response send(const Request &request);
	/** Interrompt la requête en cours, depuis n'importe quel thread. */
	void cancel() { cancelled = true; }

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
	std::string baseUrl;
	std::atomic<bool> cancelled{false};
};
