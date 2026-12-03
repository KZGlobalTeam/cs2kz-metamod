#include "s3.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#include <openssl/hmac.h>
#endif

#include <algorithm>
#include <limits>

namespace S3
{
	static bool IsAlphaNumeric(unsigned char c)
	{
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
	}

	static std::string Hex(std::string_view bytes)
	{
		constexpr char digits[] = "0123456789abcdef";
		std::string result;
		result.reserve(bytes.size() * 2);
		for (unsigned char c : bytes)
		{
			result += digits[c >> 4];
			result += digits[c & 15];
		}
		return result;
	}

	static std::string EncodePath(std::string_view path)
	{
		constexpr char digits[] = "0123456789ABCDEF";
		std::string result;
		for (unsigned char c : path)
		{
			if (IsAlphaNumeric(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/')
			{
				result += static_cast<char>(c);
			}
			else
			{
				result += '%';
				result += digits[c >> 4];
				result += digits[c & 15];
			}
		}
		return result;
	}

	static bool SHA256(std::string_view data, std::string &hash)
	{
#ifdef _WIN32
		unsigned char digest[32];
		const unsigned int length = sizeof(digest);
		if (data.size() > std::numeric_limits<ULONG>::max()
			|| BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char *>(data.data())),
						  static_cast<ULONG>(data.size()), digest, length)
				   < 0)
#else
		unsigned char digest[EVP_MAX_MD_SIZE];
		unsigned int length = 0;
		if (!EVP_Digest(data.empty() ? "" : data.data(), data.size(), digest, &length, EVP_sha256(), nullptr))
#endif
		{
			return false;
		}
		hash = Hex(std::string_view(reinterpret_cast<char *>(digest), length));
		return true;
	}

	static bool Hmac(std::string_view key, std::string_view data, std::string &result)
	{
#ifdef _WIN32
		unsigned char digest[32];
		const unsigned int length = sizeof(digest);
		if (key.size() > std::numeric_limits<ULONG>::max() || data.size() > std::numeric_limits<ULONG>::max()
			|| BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, reinterpret_cast<PUCHAR>(const_cast<char *>(key.data())), static_cast<ULONG>(key.size()),
						  reinterpret_cast<PUCHAR>(const_cast<char *>(data.data())), static_cast<ULONG>(data.size()), digest, length)
				   < 0)
#else
		unsigned char digest[EVP_MAX_MD_SIZE];
		unsigned int length = 0;
		if (key.size() > static_cast<size_t>(std::numeric_limits<int>::max())
			|| !HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()), reinterpret_cast<const unsigned char *>(data.data()), data.size(),
					 digest, &length))
#endif
		{
			return false;
		}
		result.assign(reinterpret_cast<char *>(digest), length);
		return true;
	}

	static std::string Endpoint(const Config &config)
	{
		std::string endpoint = config.endpoint;
		if (!endpoint.empty() && endpoint.back() == '/')
		{
			endpoint.pop_back();
		}
		return endpoint;
	}

	static bool IsValidPrefix(std::string_view prefix)
	{
		if (!prefix.empty() && prefix.back() == '/')
		{
			return false;
		}
		while (!prefix.empty())
		{
			const size_t end = prefix.find('/');
			const std::string_view part = prefix.substr(0, end);
			if (part.empty() || part == "." || part == "..")
			{
				return false;
			}
			if (end == std::string_view::npos)
			{
				break;
			}
			prefix.remove_prefix(end + 1);
		}
		return true;
	}

	bool Validate(const Config &config, std::string &error)
	{
		error.clear();
		const std::string endpoint = Endpoint(config);
		if (endpoint.compare(0, 8, "https://") != 0 || endpoint.size() <= 8)
		{
			error = "endpoint must be an HTTPS origin";
			return false;
		}
		// This client accepts DNS endpoints without URL userinfo, port, path, query or fragment.
		const std::string host = endpoint.substr(8);
		if (!std::all_of(host.begin(), host.end(), [](unsigned char c) { return IsAlphaNumeric(c) || c == '-' || c == '.'; })
			|| !IsAlphaNumeric(host.front()) || !IsAlphaNumeric(host.back()))
		{
			error = "endpoint must contain only an HTTPS DNS hostname";
			return false;
		}
		if (config.bucket.empty() || config.bucket == "." || config.bucket == ".."
			|| !std::all_of(config.bucket.begin(), config.bucket.end(), [](unsigned char c) { return IsAlphaNumeric(c) || c == '-' || c == '.'; }))
		{
			error = "bucket must be a nonempty S3 bucket name";
			return false;
		}
		if (config.accessKeyId.empty() || config.secretAccessKey.empty()
			|| !std::all_of(config.accessKeyId.begin(), config.accessKeyId.end(), [](unsigned char c) { return IsAlphaNumeric(c); }))
		{
			error = "accessKeyId and secretAccessKey are required; accessKeyId must be alphanumeric";
			return false;
		}
		if (config.region.empty()
			|| !std::all_of(config.region.begin(), config.region.end(), [](unsigned char c) { return IsAlphaNumeric(c) || c == '-'; }))
		{
			error = "region must be nonempty and contain only letters, digits or hyphens";
			return false;
		}
		// Avoid path normalization by the HTTP client changing the object key after signing.
		if (!IsValidPrefix(config.prefix))
		{
			error = "prefix must not contain empty or dot path segments, or start/end with a slash";
			return false;
		}
		return true;
	}

	bool Sign(const Config &config, std::string_view method, std::string_view objectName, std::string_view body, std::time_t now,
			  SignedRequest &request, std::string &error)
	{
		request = {};
		if (!Validate(config, error))
		{
			return false;
		}
		if ((method != "PUT" && method != "GET" && method != "HEAD" && method != "DELETE") || (method != "PUT" && !body.empty()))
		{
			error = "only PUT with a body or GET/HEAD/DELETE without a body are supported";
			return false;
		}
		if (objectName.empty() || objectName == "." || objectName == ".." || objectName.find('/') != std::string_view::npos
			|| objectName.find('\\') != std::string_view::npos)
		{
			error = "objectName must be a single filename";
			return false;
		}
		std::tm utc {};
#ifdef _WIN32
		const bool validTime = gmtime_s(&utc, &now) == 0;
#else
		const bool validTime = gmtime_r(&now, &utc) != nullptr;
#endif
		char date[17];
		if (!validTime || std::strftime(date, sizeof(date), "%Y%m%dT%H%M%SZ", &utc) != 16)
		{
			error = "cannot format the current UTC time";
			return false;
		}
		std::string endpoint = Endpoint(config);
		std::transform(endpoint.begin() + 8, endpoint.end(), endpoint.begin() + 8,
					   [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c); });
		const std::string path = EncodePath("/" + config.bucket + "/" + (config.prefix.empty() ? "" : config.prefix + "/") + std::string(objectName));
		SignedRequest signedRequest;
		signedRequest.url = endpoint + path;
		signedRequest.date = date;
		if (!SHA256(body, signedRequest.payloadHash))
		{
			error = "SHA256 failed";
			return false;
		}
		const std::string headers =
			"host:" + endpoint.substr(8) + "\nx-amz-content-sha256:" + signedRequest.payloadHash + "\nx-amz-date:" + date + "\n";
		const std::string signedHeaders = "host;x-amz-content-sha256;x-amz-date";
		const std::string canonical = std::string(method) + "\n" + path + "\n\n" + headers + "\n" + signedHeaders + "\n" + signedRequest.payloadHash;
		const std::string day = signedRequest.date.substr(0, 8);
		const std::string scope = day + "/" + config.region + "/s3/aws4_request";
		std::string canonicalHash, dateKey, regionKey, serviceKey, signingKey, signature;
		if (!SHA256(canonical, canonicalHash) || !Hmac("AWS4" + config.secretAccessKey, day, dateKey) || !Hmac(dateKey, config.region, regionKey)
			|| !Hmac(regionKey, "s3", serviceKey) || !Hmac(serviceKey, "aws4_request", signingKey)
			|| !Hmac(signingKey, "AWS4-HMAC-SHA256\n" + signedRequest.date + "\n" + scope + "\n" + canonicalHash, signature))
		{
			error = "SigV4 signing failed";
			return false;
		}
		signedRequest.authorization =
			"AWS4-HMAC-SHA256 Credential=" + config.accessKeyId + "/" + scope + ", SignedHeaders=" + signedHeaders + ", Signature=" + Hex(signature);
		request = std::move(signedRequest);
		return true;
	}
} // namespace S3
