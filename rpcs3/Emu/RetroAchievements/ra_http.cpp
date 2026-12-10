#include "stdafx.h"
#include "ra_internal.h"

#ifdef RPCS3_RA_ENABLED

namespace rpcs3::ra
{
	static size_t curl_write_callback(char* ptr, size_t size, size_t nmemb, void* userdata)
	{
		auto* buf = static_cast<std::string*>(userdata);
		buf->append(ptr, size * nmemb);
		return size * nmemb;
	}

	// This blocks, so it must run on a background thread.
	http_result http_perform(const std::string& url, const std::string& post_data, const std::string& bearer_token, long timeout_seconds)
	{
		http_result result;
		CURL* curl = curl_easy_init();
		if (!curl)
			return result;

		std::string user_agent;
		{
			std::lock_guard lock(s_mutex);
			user_agent = s_user_agent;
		}

#ifdef _WIN32
		curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif
		curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
		curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent.c_str());
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_callback);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result.body);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_seconds);

		if (!post_data.empty())
			curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_data.c_str());

		curl_slist* headers = nullptr;
		if (!bearer_token.empty())
		{
			headers = curl_slist_append(nullptr, ("Authorization: Bearer " + bearer_token).c_str());
			curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
		}

		result.code = curl_easy_perform(curl);
		if (result.code == CURLE_OK)
			curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &result.status);
		else
			ra_log.error("HTTP request failed: %s (url='%s')", curl_easy_strerror(result.code), url);

		curl_slist_free_all(headers);
		curl_easy_cleanup(curl);
		return result;
	}

	void server_call(const rc_api_request_t* request,
		rc_client_server_callback_t callback, void* callback_data, rc_client_t* /*client*/)
	{
		struct request_state
		{
			std::string url;
			std::string post_data;
			rc_client_server_callback_t callback;
			void* callback_data;
		};

		auto state = std::make_unique<request_state>(request_state{
			request->url,
			request->post_data ? request->post_data : "",
			callback,
			callback_data});

		begin_background_job();
		std::thread([state = std::move(state)]()
		{
			const background_job_scope job;
			const http_result http = http_perform(state->url, state->post_data, {}, rcheevos_request_timeout_seconds);

			// rcheevos retries on network errors, but not when curl_easy_init fails.
			rc_api_server_response_t response{};
			if (http.code == CURLE_OK)
			{
				response.body = http.body.c_str();
				response.body_length = http.body.size();
				response.http_status_code = static_cast<int>(http.status);
			}
			else if (http.code == CURLE_FAILED_INIT)
			{
				response.http_status_code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
			}
			else
			{
				response.body = curl_easy_strerror(http.code);
				response.body_length = std::strlen(response.body);
				response.http_status_code = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
			}

			state->callback(&response, state->callback_data);
		}).detach();
	}
} // namespace rpcs3::ra

#endif
