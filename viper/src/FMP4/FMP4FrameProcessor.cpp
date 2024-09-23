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

#include "FMP4FrameProcessor.h"
#include "FMP4FrameWriter.h"
#include "rdk_debug.h"
#include "telemetry_busmessage_sender.h"

#include <iostream>

constexpr uint32_t VIPER_THRESHHOLD_COUNT = 4;

FMP4FrameProcessor::FMP4FrameProcessor(const _InitConfig& initConfig) {
    m_initConfig = initConfig;
    isConfigUpdated = false;
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): FMP4FrameProcessor::constructor \n", __FUNCTION__,__LINE__);
}

void FMP4FrameProcessor::InitFrameProcessor(const frameConfig& frameConfig) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s%d): FMP4FrameProcessor::InitFrameProcessor \n", __FUNCTION__,__LINE__);
    m_curlUploder = std::unique_ptr<curlUploader>(new curlUploader ());

    //override upload url and auth token if set in init config
    if (!m_initConfig._uploadURL.empty()) {
        RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVRPOLL","%s(%d): setting init config upload url end point\n", __FUNCTION__, __LINE__);
        m_curlUploder->setEndpoint(m_initConfig._uploadURL);
    }
    if (!m_initConfig._authToken.empty()) {
        RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVRPOLL","%s(%d): setting init config upload auth token field\n", __FUNCTION__, __LINE__);
        m_curlUploder->setAuth(m_initConfig._authToken);
    }

    m_frameWriter = std::unique_ptr<FMP4FrameWriter> (new FMP4FrameWriter());
    //set clip availabe callback
    m_frameWriter->SetClipAvailabeCallback(this);
    m_frameWriter->initWriter(frameConfig);

    std::thread clipUploaderThread (&FMP4FrameProcessor::uploadClip,this);
    pthread_setname_np(clipUploaderThread.native_handle(), "clipUploaderThread");
    clipUploaderThread.detach();
}

void FMP4FrameProcessor::updateFrameProcessorConfig(const _InitConfig& initConfig) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): FMP4FrameProcessor::updateFrameProcessorConfig \n", __FUNCTION__,__LINE__);
    m_initConfig = initConfig;
    isConfigUpdated = true;
}

FrameProcessingError FMP4FrameProcessor::ProcessFrame(const EncodedFrame&& encodedFrame)  {
    FrameProcessingError ret = FrameProcessingError::None;
    FrameWriterError frameWriterError = FrameWriterError::None;
    frameWriterError = m_frameWriter->writeFrameToContainer(std::move(encodedFrame));
    if (frameWriterError != FrameWriterError::None) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error writing frame to container %d \n", __FUNCTION__, __LINE__, frameWriterError);
        ret = FrameProcessingError::InvalidFrame;
    }
    return ret;
}

void FMP4FrameProcessor::onClipAvailable(const std::string& cvrRecName) {
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d):  onClipAvailable %s \n",__FUNCTION__, __LINE__, cvrRecName.c_str());
    std::string clipToDelete = "";

    uint32_t clips_queue_size = m_clipNamesQueue.size();
    if (clips_queue_size > VIPER_THRESHHOLD_COUNT) {
        clipToDelete = m_clipNamesQueue.front();
        m_clipNamesQueue.pop();
        if (std::remove(clipToDelete.c_str()) != 0) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Error deleting older clip  %s\n", __FUNCTION__, __LINE__, clipToDelete.c_str());
        } else {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): Flushing old clip from queue %s\n", __FUNCTION__, __LINE__, clipToDelete.c_str());
            t2_event_d("CVR_ERR_FlushOldClips", 1);
        }
    }
    {
        std::unique_lock<std::mutex> queueCliplock(m_queueClipMutex);
        m_clipNamesQueue.push(cvrRecName);
    }
    // Notify clip upload thread that a new clip is produced for upload
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): Notify after pushing clip name in queue\n", __FUNCTION__, __LINE__);
    m_clipAvailable.notify_one();
}

void FMP4FrameProcessor::SetClipUploadStatusCallback(ICvrUploadStatusCallback* clipUploadStatusCallback) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): SetClipUploadStatusCallback call\n", __FUNCTION__, __LINE__);
    m_clipUploadStatusCallback = clipUploadStatusCallback;
}

void FMP4FrameProcessor::toggleAudio(audioStatus val) {
    if ( m_audioStatus != val ) {
        m_audioStatus = val;
        RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): toggleAudio status is %d\n", __FUNCTION__, __LINE__,m_audioStatus);
        m_frameWriter->toggleAudio(m_audioStatus);
    }
}

void FMP4FrameProcessor::uploadClip() {

    while (1)
    {
        std::string clipToUpload = "";
        std::unique_lock<std::mutex> queueCliplock(m_queueClipMutex);
        RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR", "%s(%d): waiting on lock for queue \n", __FUNCTION__, __LINE__);

        // Wait until a frame is available or exit if signaled to stop
        m_clipAvailable.wait(queueCliplock, [this] { return (!m_clipNamesQueue.empty()); });

        if (!m_clipNamesQueue.empty()) {
            // Get the next clip name from the queue and pass it to uplaoder object
            clipToUpload = m_clipNamesQueue.front();
            m_clipNamesQueue.pop();
            queueCliplock.unlock();
            RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR", "%s(%d): After popping encoded clip from queue\n", __FUNCTION__, __LINE__);

            uploadStatus status;
            //update config if changed
            if( isConfigUpdated ) {
                if (!m_initConfig._uploadURL.empty()) {
                    RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVRPOLL","%s(%d): updating init config upload url end point\n", __FUNCTION__, __LINE__);
                    m_curlUploder->setEndpoint(m_initConfig._uploadURL);
                }
                if (!m_initConfig._authToken.empty()) {
                    RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVRPOLL","%s(%d): updating init config upload auth token field\n", __FUNCTION__, __LINE__);
                    m_curlUploder->setAuth(m_initConfig._authToken);
                }
                isConfigUpdated = false;
            }

            //upload call
            status = m_curlUploder->uploadFile(clipToUpload);

            // Invoke the callback
            if (m_clipUploadStatusCallback) {
                RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): Notify upload status %d for %s clip\n", __FUNCTION__, __LINE__,status,clipToUpload.c_str());
                m_clipUploadStatusCallback->onUploadResult(clipToUpload,status);
            }
        }
    }
}
