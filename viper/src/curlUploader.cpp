/**
##########################################################################
# If not stated otherwise in this file or this component's LICENSE
# file the following copyright and licenses apply:
#
# Copyright 2024 RDK Management
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
##########################################################################
**/
#include <iostream>
#include <string>
#include <fstream>
#include <vector>
#include <curl/curl.h>
#include "curlUploader.h"
#include "rdk_debug.h"
#include "telemetry_busmessage_sender.h"

curlUploader::curlUploader()  {
    m_endpoint = DEFAULT_UPLOAD_SERVER ;
    m_auth = DEFAULT_UPLOAD_TOKEN;
    curl_global_init(CURL_GLOBAL_DEFAULT);
    m_curlHandle = curl_easy_init();
    if (!m_curlHandle) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error in m_curlHandle initialization \n", __FUNCTION__, __LINE__);
    }
}

curlUploader::~curlUploader() {
    if (m_curlHandle) {
        curl_easy_cleanup(m_curlHandle);
    }
    curl_global_cleanup();
}

void curlUploader::setEndpoint(const std::string& endpoint) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): endpoint is %s\n", __FUNCTION__, __LINE__,endpoint.c_str());
    m_endpoint = endpoint;
}

void curlUploader::setAuth(const std::string& authToken) {
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): auth is %s\n", __FUNCTION__, __LINE__,authToken.c_str());
    m_auth = "Authorization: " + authToken;
}

uploadStatus curlUploader::uploadFile(const std::string& fileName) {
    RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): Upload started for %s\n", __FUNCTION__, __LINE__, fileName.c_str());
    uploadStatus status = uploadStatus::UPLOAD_FAILURE;

    if (!m_curlHandle) {
        RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Invalid m_curlHandle \n", __FUNCTION__, __LINE__);
        return status;
    }

    int32_t retryCount = 0;
    const int32_t MAX_RETRY_COUNT = 2;
    CURLcode res = CURLE_FAILED_INIT;

    do {
        // Clean up the existing handle if retrying
        if (retryCount > 0) {
            curl_easy_cleanup(m_curlHandle);  // Cleanup the old handle
            m_curlHandle = curl_easy_init(); // Reinitialize the handle
            if (!m_curlHandle) {
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Failed to reinitialize m_curlHandle on retry %d\n", __FUNCTION__, __LINE__, retryCount);
                break; // Abort if handle cannot be reinitialized
            }
        }

        // Initialize headers and MIME for each retry
        struct curl_slist *headerlist = nullptr;
        static const char buf[] = "Expect:";

        headerlist = curl_slist_append(headerlist, buf);
        if (!headerlist) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Failed to create header list\n", __FUNCTION__, __LINE__);
            break;
        }

        /* Add auth header */
        headerlist = curl_slist_append(headerlist, m_auth.c_str());
        if (!headerlist) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Error in adding auth header\n", __FUNCTION__, __LINE__);
            curl_slist_free_all(headerlist);
            break;
        }

        // Initialize MIME form
        curl_mime *mime = curl_mime_init(m_curlHandle);
        if (!mime) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Failed to initialize MIME\n", __FUNCTION__, __LINE__);
            curl_slist_free_all(headerlist);
            break;
        }

        curl_mimepart *part = curl_mime_addpart(mime);
        if (!part) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Failed to add MIME part\n", __FUNCTION__, __LINE__);
            curl_mime_free(mime);
            curl_slist_free_all(headerlist);
            break;
        }
        curl_mime_name(part, "file");
        curl_mime_filedata(part, fileName.c_str());

        // Set CURL options
        curl_easy_setopt(m_curlHandle, CURLOPT_DNS_CACHE_TIMEOUT, DEFAULT_DNS_CACHE_TIMEOUT);
        curl_easy_setopt(m_curlHandle, CURLOPT_CONNECTTIMEOUT, DEFAULT_CONNECT_TIMEOUT);
        curl_easy_setopt(m_curlHandle, CURLOPT_TIMEOUT, DEFAULT_TIMEOUT);
        curl_easy_setopt(m_curlHandle, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(m_curlHandle, CURLOPT_POSTREDIR, CURL_REDIR_POST_ALL);
        curl_easy_setopt(m_curlHandle, CURLOPT_URL, m_endpoint.c_str());
        curl_easy_setopt(m_curlHandle, CURLOPT_HTTPHEADER, headerlist);
        curl_easy_setopt(m_curlHandle, CURLOPT_MIMEPOST, mime);
        //curl_easy_setopt(m_curlHandle, CURLOPT_VERBOSE, 1L);
        curl_easy_setopt(m_curlHandle, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(m_curlHandle, CURLOPT_SSL_VERIFYHOST, 2L);

        // Perform the CURL request
        res = curl_easy_perform(m_curlHandle);
        // Cleanup MIME and headers immediately after each attempt i.e. both success & failure
        curl_mime_free(mime);
        curl_slist_free_all(headerlist);

        if (res != CURLE_OK) {
            retryCount++;
            if (retryCount == MAX_RETRY_COUNT-1) {
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): curl upload status: %d (%s) %s\n", __FUNCTION__, __LINE__, res, curl_easy_strerror(res), fileName.c_str());
                t2_event_s("ClipULstatus_split", "curl upload status:");
            }
        } else {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): curl upload status: %d (%s) %s\n", __FUNCTION__, __LINE__, res, curl_easy_strerror(res), fileName.c_str());
            t2_event_s("ClipULstatus_split", "curl upload status:");
            long httpCode = 0;
            curl_easy_getinfo(m_curlHandle, CURLINFO_RESPONSE_CODE, &httpCode);
            if ( httpCode >= HTTPSTATUS_OK && httpCode < HTTPSTATUS_REDIRECT ) {
                break;
            } else {
                retryCount++;
                if (retryCount == MAX_RETRY_COUNT-1) {
                    RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): http upload status: %ld \n", __FUNCTION__, __LINE__, httpCode);
                    t2_event_s("ClipULhttpstatus_split", "http upload status:");
                }
                res = CURLE_FAILED_INIT;
            }
        }

    } while (res != CURLE_OK && retryCount < MAX_RETRY_COUNT);

    if (res != CURLE_OK) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): kvsclip upload unsuccessful %s\n",__FUNCTION__, __LINE__,fileName.c_str());
        t2_event_d("KVS_ERR_ClipUploadFail", 1);
    } else {
        RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): kvsclip upload successful %s\n", __FUNCTION__, __LINE__, fileName.c_str());
        t2_event_d("KVS_INFO_ClipUpload", 1);
    }

    if (res == CURLE_OK) {
        status = uploadStatus::UPLOAD_SUCCESS ;
    } else {
        status = uploadStatus::UPLOAD_FAILURE ;
    }

    return status;
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): upload finished for %s\n", __FUNCTION__, __LINE__,fileName.c_str());
}
