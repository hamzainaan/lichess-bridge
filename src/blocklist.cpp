#include "blocklist.h"

#include "http.h"
#include "util.h"

#include <utility>

namespace
{
	constexpr size_t MAX_LIST_BYTES = 4 * 1024 * 1024;
	constexpr int FETCH_TIMEOUT_MS = 20000;

	bool validName(std::string_view name)
	{
		if (name.empty() || name.size() > 30)
			return false;
		for (const char c : name)
		{
			const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
			const bool digit = c >= '0' && c <= '9';
			if (!letter && !digit && c != '_' && c != '-')
				return false;
		}
		return true;
	}
}

namespace blocklist
{
	std::vector<std::string> parse(std::string_view text)
	{
		std::vector<std::string> names;
		size_t start = 0;
		while (start < text.size())
		{
			const size_t end = text.find('\n', start);
			const std::string line = util::trim(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
			start = end == std::string_view::npos ? text.size() : end + 1;

			if (line.empty() || line[0] == '#')
				continue;
			const size_t space = line.find_first_of(" \t");
			const std::string_view name = std::string_view(line).substr(0, space);
			if (validName(name))
				names.push_back(util::lower(name));
		}
		return names;
	}
}

Blocklist::Blocklist(const std::vector<std::string> &names, std::vector<std::string> urls) : urls(std::move(urls)), online(this->urls.size())
{
	for (const std::string &name : names)
		local.insert(util::lower(name));
}

bool Blocklist::contains(std::string_view name) const
{
	const std::string key = util::lower(name);
	std::lock_guard<std::mutex> lock(mutex);
	if (local.contains(key))
		return true;
	for (const NameSet &names : online)
		if (names.contains(key))
			return true;
	return false;
}

size_t Blocklist::size() const
{
	std::lock_guard<std::mutex> lock(mutex);
	NameSet all = local;
	for (const NameSet &names : online)
		all.insert(names.begin(), names.end());
	return all.size();
}

void Blocklist::refresh(const std::atomic<bool> *stop)
{
	for (size_t index = 0; index < urls.size(); ++index)
	{
		if (stop && stop->load())
			return;
		NameSet names;
		std::string error;
		if (!fetch(urls[index], names, error, stop))
		{
			util::warn("block list " + urls[index] + " not updated: " + error);
			continue;
		}
		std::lock_guard<std::mutex> lock(mutex);
		online[index] = std::move(names);
	}
}

bool Blocklist::fetch(const std::string &url, NameSet &names, std::string &error, const std::atomic<bool> *stop)
{
	static const std::atomic<bool> never{ false };
	std::string body;
	bool tooLarge = false;
	const auto sink = [&](std::string_view chunk) {
		if (body.size() + chunk.size() > MAX_LIST_BYTES)
		{
			tooLarge = true;
			return false;
		}
		body.append(chunk);
		return true;
	};

	int status = 0;
	const std::vector<std::string> headers{ "Accept: text/plain", "User-Agent: lichess-bridge/1.0" };
	const bool ok = http::stream(url, headers, sink, status, error, stop ? *stop : never, FETCH_TIMEOUT_MS);
	if (tooLarge)
		return error = "list is larger than 4 MiB", false;
	if (!ok)
		return error = error.empty() ? "request failed" : error, false;
	if (status < 200 || status >= 300)
		return error = "http " + std::to_string(status), false;

	for (std::string &name : blocklist::parse(body))
		names.insert(std::move(name));
	if (names.empty())
		return error = "no usernames in the response", false;
	return true;
}
