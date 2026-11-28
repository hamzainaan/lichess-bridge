#pragma once

#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace blocklist
{
	std::vector<std::string> parse(std::string_view text);
}

class Blocklist
{
public:
	Blocklist(const std::vector<std::string> &names, std::vector<std::string> urls);

	bool contains(std::string_view name) const;
	bool hasOnlineLists() const { return !urls.empty(); }
	size_t size() const;
	void refresh(const std::atomic<bool> *stop);

private:
	using NameSet = std::unordered_set<std::string>;

	static bool fetch(const std::string &url, NameSet &names, std::string &error, const std::atomic<bool> *stop);

	NameSet local;
	std::vector<std::string> urls;
	std::vector<NameSet> online;
	mutable std::mutex mutex;
};
