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
#pragma once

#include <iostream>
#include <string>
#include <curl/curl.h>
#include "ICvrUploadStatusCallback.h"

constexpr const char* DEFAULT_UPLOAD_SERVER = "http://test.com/upload";
constexpr const char* DEFAULT_UPLOAD_TOKEN = "testToken";
constexpr uint32_t DEFAULT_DNS_CACHE_TIMEOUT = 60;
constexpr uint32_t DEFAULT_CONNECT_TIMEOUT = 5;
constexpr uint32_t DEFAULT_TIMEOUT = 10;
constexpr long HTTPSTATUS_OK = 200;
constexpr long HTTPSTATUS_REDIRECT = 300;

class curlUploader {
public:
    curlUploader();
    ~curlUploader();

    //callback api's
    void setEndpoint(const std::string& endpoint);
    void setAuth(const std::string& authToken);
    uploadStatus uploadFile(const std::string& fileName) ;

private:
    CURL* m_curlHandle;
    std::string m_endpoint;
    std::string m_auth;
    std::string m_clipName;
};
