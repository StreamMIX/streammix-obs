#include "http-transport.hpp"

#include <curl/curl.h>

static constexpr long CONNECT_TIMEOUT_MS = 5000;
static constexpr long TIMEOUT_MS = 10000;
static constexpr size_t MAX_RESPONSE = 4096;

struct HeadersDeleter {
	void operator()(curl_slist *list) const { curl_slist_free_all(list); }
};
using Headers = std::unique_ptr<curl_slist, HeadersDeleter>;

static void add(Headers &headers, const std::string &line)
{
	headers.reset(curl_slist_append(headers.release(), line.c_str()));
}

struct HttpTransport::Impl {
	/** Réutilisé d'une requête à l'autre : la connexion reste ouverte. */
	std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl{curl_easy_init(), curl_easy_cleanup};
	std::string authorization;
};

static size_t onData(char *data, size_t size, size_t count, void *param)
{
	auto &body = *static_cast<std::string *>(param);
	if (body.size() + size * count > MAX_RESPONSE)
		return 0;
	body.append(data, size * count);
	return size * count;
}

static int onProgress(void *param, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	return *static_cast<std::atomic<bool> *>(param) ? 1 : 0;
}

HttpTransport::HttpTransport(std::string url, const std::string &key)
	: impl(std::make_unique<Impl>()),
	  baseUrl(std::move(url))
{
	impl->authorization = "Authorization: Bearer " + key;
}

HttpTransport::~HttpTransport() = default;

Response HttpTransport::send(const Request &request)
{
	CURL *curl = impl->curl.get();
	if (!curl || cancelled)
		return {};

	Headers headers;
	add(headers, impl->authorization);
	if (request.body) {
		add(headers, std::string("Content-Type: ") + request.contentType);
		add(headers, "Expect:");
	}

	Response response;
	curl_easy_reset(curl);
	curl_easy_setopt(curl, CURLOPT_URL, (baseUrl + request.path).c_str());
	// Pas de redirection : la clé ne doit partir que vers ce serveur.
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
	if (request.body) {
		curl_easy_setopt(curl, CURLOPT_POST, 1L);
		curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method);
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body->data());
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body->size()));
	}
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers.get());
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, onData);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, onProgress);
	curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &cancelled);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, CONNECT_TIMEOUT_MS);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, TIMEOUT_MS);

	if (curl_easy_perform(curl) != CURLE_OK)
		return {};
	long status = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	response.status = static_cast<int>(status);
	return response;
}
