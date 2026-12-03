#include "http.h"

namespace HTTP
{
	std::vector<InFlightRequest *> g_InFlightRequests;

	const char *MethodName(Method method)
	{
		switch (method)
		{
			case Method::GET:
				return "GET";
			case Method::HEAD:
				return "HEAD";
			case Method::DELETE_:
				return "DELETE";
			case Method::POST:
				return "POST";
			case Method::PUT:
				return "PUT";
			case Method::PATCH:
				return "PATCH";
		}
		return "UNKNOWN";
	}

	void Request::SetQuery(std::string key, std::string value)
	{
		url += hasQueryParams ? "&" : "?";
		url += key;
		url += "=";
		url += value;
		hasQueryParams = true;
	}

	void Request::SetHeader(std::string name, std::string value)
	{
		headers[name] = value;
	}

	void Request::SetBody(std::string body, std::string contentType)
	{
		this->body = std::move(body);
		this->contentType = std::move(contentType);
	}

	void Request::Send(ResponseCallback onResponse, ErrorCallback onError) const
	{
		ISteamHTTP *http = SteamGameServerHTTP();
		if (!http)
		{
			KZ_LOG_WARN(LogChannel::General, "[HTTP] Failed to send HTTP request as the steam API is not yet initialized.\n");
			if (onError)
			{
				onError();
			}
			return;
		}

		EHTTPMethod volvoMethod;

		switch (method)
		{
			case Method::GET:
				volvoMethod = k_EHTTPMethodGET;
				break;
			case Method::HEAD:
				volvoMethod = k_EHTTPMethodHEAD;
				break;
			case Method::DELETE_:
				volvoMethod = k_EHTTPMethodDELETE;
				break;
			case Method::POST:
				volvoMethod = k_EHTTPMethodPOST;
				break;
			case Method::PUT:
				volvoMethod = k_EHTTPMethodPUT;
				break;
			case Method::PATCH:
				volvoMethod = k_EHTTPMethodPATCH;
				break;
		}

		auto handle = http->CreateHTTPRequest(volvoMethod, url.c_str());
		auto fail = [http, handle, &onError]()
		{
			if (handle != INVALID_HTTPREQUEST_HANDLE)
			{
				http->ReleaseHTTPRequest(handle);
			}
			if (onError)
			{
				onError();
			}
		};
		if (handle == INVALID_HTTPREQUEST_HANDLE || (requireVerifiedCertificate && !http->SetHTTPRequestRequiresVerifiedCertificate(handle, true)))
		{
			fail();
			return;
		}

		if (method >= Method::POST)
		{
			if (!http->SetHTTPRequestRawPostBody(handle, contentType.c_str(), (u8 *)body.data(), body.size()))
			{
				KZ_LOG_WARN(LogChannel::General, "[HTTP] Failed to set request body.\n");
				fail();
				return;
			}
		}

		for (const auto &[name, value] : headers)
		{
			if (!http->SetHTTPRequestHeaderValue(handle, name.c_str(), value.c_str()))
			{
				KZ_LOG_WARN(LogChannel::General, "[HTTP] Failed to set request header.\n");
				fail();
				return;
			}
		}

		SteamAPICall_t steamCallHandle = k_uAPICallInvalid;

		if (!http->SendHTTPRequest(handle, &steamCallHandle))
		{
			KZ_LOG_WARN(LogChannel::General, "[HTTP] Failed to send HTTP request.\n");
			// Clean up here because the completion callback will never fire without a call handle.
			fail();
			return;
		}
		// Log detailed HTTP requests for debugging.
		if (LoggingSystem_IsChannelEnabled(GetServiceChannel(LogChannel::General), LS_DETAILED))
		{
			KZ_LOG_DEBUG(LogChannel::General, "[HTTP] Sending HTTP %s request to `%s`\n", MethodName(method), url.c_str());
			if (!body.empty() && contentType == "application/json")
			{
				KZ_LOG_DEBUG(LogChannel::General, "[HTTP] Body: %s\n", body.c_str());
			}
			else if (!body.empty())
			{
				KZ_LOG_DEBUG(LogChannel::General, "[HTTP] Body: %zu bytes of %s\n", body.size(), contentType.c_str());
			}
			if (!headers.empty())
			{
				KZ_LOG_DEBUG(LogChannel::General, "[HTTP] Headers:\n");
				for (const auto &[name, value] : headers)
				{
					const bool sensitive = !V_stricmp(name.c_str(), "Authorization") || !V_stricmp(name.c_str(), "X-Amz-Security-Token");
					KZ_LOG_DEBUG(LogChannel::General, "[HTTP]   %s: %s\n", name.c_str(), sensitive ? "[redacted]" : value.c_str());
				}
			}
		}
		new InFlightRequest(handle, steamCallHandle, url, onResponse, onError);
	}

	std::optional<std::string> Response::Header(const char *name) const
	{
		ISteamHTTP *http = SteamGameServerHTTP();
		u32 headerValueSize;

		if (!http || !http->GetHTTPResponseHeaderSize(requestHandle, name, &headerValueSize))
		{
			return std::nullopt;
		}

		u8 *rawHeaderValue = new u8[headerValueSize + 1];

		if (!http->GetHTTPResponseHeaderValue(requestHandle, name, rawHeaderValue, headerValueSize))
		{
			delete[] rawHeaderValue;
			return std::nullopt;
		}

		rawHeaderValue[headerValueSize] = '\0';

		std::string headerValue = std::string((char *)rawHeaderValue);
		delete[] rawHeaderValue;

		return headerValue;
	}

	std::optional<std::string> Response::Body() const
	{
		std::optional<std::vector<char>> rawBody = RawBody();

		if (rawBody.has_value())
		{
			return std::make_optional(std::string(rawBody->data(), rawBody->size()));
		}

		return std::nullopt;
	}

	std::optional<std::vector<char>> Response::RawBody() const
	{
		ISteamHTTP *http = SteamGameServerHTTP();
		u32 responseBodySize;

		if (!http || !http->GetHTTPResponseBodySize(requestHandle, &responseBodySize))
		{
			return std::nullopt;
		}

		std::vector<char> rawResponseBody(responseBodySize);

		if (!http->GetHTTPResponseBodyData(requestHandle, (u8 *)rawResponseBody.data(), responseBodySize))
		{
			return std::nullopt;
		}

		return std::make_optional(std::move(rawResponseBody));
	}

	void InFlightRequest::OnRequestCompleted(HTTPRequestCompleted_t *completedRequest, bool failed)
	{
		if (failed)
		{
			KZ_LOG_WARN(LogChannel::General, "[HTTP] request to `%s` failed with code %d\n", url.c_str(), completedRequest->m_eStatusCode);
			if (onError)
			{
				onError();
			}
			// ~InFlightRequest releases the underlying HTTP request.
			delete this;
			return;
		}

		Response response(completedRequest->m_eStatusCode, completedRequest->m_hRequest);
		if (LoggingSystem_IsChannelEnabled(GetServiceChannel(LogChannel::General), LS_DETAILED))
		{
			KZ_LOG_DEBUG(LogChannel::General, "[HTTP] Received response for request to `%s` with status code %d\n", url.c_str(), response.status);
			if (!response.Body().has_value())
			{
				KZ_LOG_DEBUG(LogChannel::General, "[HTTP] Response has no body.\n");
			}
			else
			{
				KZ_LOG_DEBUG(LogChannel::General, "[HTTP] Response body: %s\n", response.Body()->c_str());
			}
		}
		if (onResponse)
		{
			onResponse(response);
		}

		// ~InFlightRequest releases the underlying HTTP request.
		// It has to outlive onResponse because Response reads the body lazily through that handle.
		delete this;
	}

	void Cleanup()
	{
		while (!g_InFlightRequests.empty())
		{
			// The destructor removes the request from g_InFlightRequests and releases its handle.
			delete g_InFlightRequests.back();
		}
	}
} // namespace HTTP
