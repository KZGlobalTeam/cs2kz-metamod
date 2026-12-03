#pragma once

#include <ctime>
#include <string>
#include <string_view>

// Minimal path-style S3 requests. Transport and retries belong to the caller.
namespace S3
{
	struct Config
	{
		std::string endpoint;
		std::string bucket;
		std::string accessKeyId;
		std::string secretAccessKey;
		std::string prefix = "replays";
		std::string region = "auto";
	};

	struct SignedRequest
	{
		std::string url;
		std::string date;
		std::string payloadHash;
		std::string authorization;
	};

	// Errors never contain configuration values or credentials.
	bool Validate(const Config &config, std::string &error);
	// Only PUT, GET, HEAD and DELETE are supported. objectName is a single filename, not an encoded URL.
	bool Sign(const Config &config, std::string_view method, std::string_view objectName, std::string_view body, std::time_t now,
			  SignedRequest &request, std::string &error);
} // namespace S3
