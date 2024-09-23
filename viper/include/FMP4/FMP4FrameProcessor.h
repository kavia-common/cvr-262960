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

#include "IFrameProcessor.h"
#include "IFrameWriter.h"
#include "curlUploader.h"
#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>

#ifdef __cplusplus
extern "C"
{
#endif
#include "sysUtils.h"
#include "rdk_debug.h"
#include "dev_config.h"
#include "polling_config.h"
#ifdef __cplusplus
}
#endif

// Implementation of IFrameProcessor
class FMP4FrameProcessor : public IFrameProcessor, ICvrClipAvailableCallback {
public:
    //IFrameProcessor api's
    FMP4FrameProcessor(const _InitConfig& initConfig);
    void InitFrameProcessor(const frameConfig& frameConfig)  override;
    FrameProcessingError ProcessFrame(const EncodedFrame&& frame) override;
    void toggleAudio(audioStatus val) override;
    void updateFrameProcessorConfig(const _InitConfig& initConfig) override;
    void SetClipUploadStatusCallback(ICvrUploadStatusCallback* clipUploadStatusCallback) override;

    //ICvrClipAvailableCallback api's
    void onClipAvailable(const std::string& cvrRecName) override;

private:
    std::unique_ptr<IFrameWriter> m_frameWriter;
    ICvrUploadStatusCallback* m_clipUploadStatusCallback;
    _InitConfig m_initConfig;
    audioStatus m_audioStatus;
    std::queue<std::string> m_clipNamesQueue;
    std::mutex m_queueClipMutex;
    std::condition_variable m_clipAvailable;
    std::unique_ptr<curlUploader> m_curlUploder;
    bool isConfigUpdated;
    void uploadClip();
};
