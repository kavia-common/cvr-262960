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

#include "IFrameReader.h"
#include "ICvrUploadStatusCallback.h"
#include "ICvrClipAvailableCallback.h"
#include "IFrameProcessor.h"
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

#include "rtConnection.h"
#include "rtLog.h"
#include "rtMessage.h"
#include "RFCCommon.h"

constexpr char XFINITY_POLLING_SEQ_FILE[] = "/tmp/.xfinity_polling_sequence";
constexpr char CVR_TYPECHANGE_FLAG[] = "/tmp/.cvr_typechange_flag";
constexpr uint8_t XFINITY_POLLING_CONFIG_TIMEOUT = 90;

enum class ClipUploadStatus : int32_t {
    CVR_UPLOAD_OK = 0,
    CVR_UPLOAD_FAIL,
    CVR_UPLOAD_CONNECT_ERR,
    CVR_UPLOAD_SEND_ERR,
    CVR_UPLOAD_RESPONSE_ERROR,
    CVR_UPLOAD_TIMEOUT,
    CVR_UPLOAD_MAX,
    CVR_UPLOAD_CURL_ERR
};

// Main Manager class coordinating the flow
class CvrManager : public ICvrUploadStatusCallback, ICvrClipStatusCallback {
public:
    CvrManager(const _InitConfig initConfig);
    int Init();
    void Close();
    void Start();

    //ICvrUploadStatusCallback api's
    void onUploadResult(const std::string& cvrRecName,uploadStatus uploadstatus) ;

    //ICvrClipStatusCallback api's
    void onClipFragmentStatusChange(const std::string& cvrRecName, ClipStatus status) override;

private:
    cvr_provision_info_t m_cloudRecorderInfo;
    viper_config_t m_viperCloudRecorderInfo;
    kvs_provision_info_t m_kvsCloudRecorderInfo;
    std::unique_ptr<IFrameReader> m_frameReader;
    std::unique_ptr<IFrameProcessor> m_frameProcessor;
    std::thread m_frameReaderThread;
    std::thread m_frameProcessorThread;
    static rtConnection ms_connectionRecv;
    static rtConnection ms_connectionSend;
    static volatile bool ms_smartTnEnabled;
    static bool ms_rtmessageCVRThreadExit;
    uint8_t check_polling_config_timeout;
    audioStatus m_audioStatus;
    int32_t m_cvrClipDuration;
    int32_t m_iscvrenabled;
    int32_t m_isviperenabled;
    int32_t m_iskvsenabled;
    _InitConfig m_initConfig;
    frameConfig m_frameConfig;
    static volatile sig_atomic_t m_termFlag;
    static volatile sig_atomic_t m_reloadCVRFlag;

    //private apis
    int32_t read_cvr_config(cvr_provision_info_t *pCloudRecorderInfo);
    int32_t read_viper_config(viper_config_t *pViperCloudRecorderInfo);
    int32_t read_kvs_config(kvs_provision_info_t *pKVSCloudRecorderInfo);
    void IsUserAudioStatusChanged();
    void processFrame();
    void readFrame();

    //static apis
    static void on_message_smt_TN(rtMessageHeader const* hdr, uint8_t const* buff, uint32_t n, void* closure);
    static void on_message_cvrconf(rtMessageHeader const* hdr, uint8_t const* buff, uint32_t n, void* closure);
    static void receive_rtmessage();
    static void notify_smt_TN_clipStatus(ClipStatus status, const char* clip_name);
    static void notify_smt_TN_uploadStatus(ClipUploadStatus status, const char* upload_fname);
    static void register_signal_handler(void);
    static void signal_handler(int s);
};
