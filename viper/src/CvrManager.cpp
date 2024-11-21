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
#include <vector>
#include <memory>
#include <fstream>
#include <sstream>
#include <functional>
#include "CvrManager.h"
#include "H264FrameReader.h"
#include "FMP4FrameProcessor.h"
#include "KVSFrameProcessor.h"
#include "telemetry_busmessage_sender.h"


//static variables
volatile bool CvrManager::ms_smartTnEnabled= true;
volatile sig_atomic_t CvrManager::m_termFlag = 0 ;
volatile sig_atomic_t CvrManager::m_reloadCVRFlag = 0 ;
bool CvrManager::ms_rtmessageCVRThreadExit = false;
rtConnection CvrManager::ms_connectionRecv;
rtConnection CvrManager::ms_connectionSend;

//Api to remove .mp4 extension from the clip name
static std::string getClipName(const std::string& clipPath)
{
    std::size_t lastSlash = clipPath.find_last_of("/\\");
    std::size_t lastDot = clipPath.find_last_of('.');
    std::string clipName = clipPath.substr(lastSlash + 1, lastDot - lastSlash - 1);
    return clipName;
}

// Main Manager class coordinating the flow
CvrManager::CvrManager( const _InitConfig initConfig) :
            m_initConfig(initConfig),
            check_polling_config_timeout( XFINITY_POLLING_CONFIG_TIMEOUT ),
            m_iscvrenabled(0),
            m_iskvsenabled(0),
            m_isviperenabled(0) {
    if(m_initConfig._isAudioEnabled) {
        m_audioStatus = audioStatus::AUDIO_ENABLED;
    } else {
        m_audioStatus = audioStatus::AUDIO_DISABLED;
    }
}

/** @description: cvr conf read api
 *  @param[in] pcloudRecorderInfo : cvr_provision_info_t pointer
 *  @return: int32_t
 */
int32_t CvrManager::read_cvr_config(cvr_provision_info_t *pcloudRecorderInfo) {
    // Check if the pointer is NULL
    if (pcloudRecorderInfo == NULL) {
        RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): NULL pointer passed to read_cvr_config!\n", __FUNCTION__, __LINE__);
        return -1;
    }

    // Initialize the memory pointed to by pcloudRecorderInfo to zero
    memset(pcloudRecorderInfo, 0, sizeof(cvr_provision_info_t));
    if(readCloudRecorderConfig(pcloudRecorderInfo))
    {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read cloud recorder configuration error!\n", __FUNCTION__, __LINE__);
        return -1;
    }

    m_iscvrenabled = static_cast<int32_t>(atoi(pcloudRecorderInfo->enable));
    m_cvrClipDuration = static_cast<int32_t>(atoi(pcloudRecorderInfo->cvr_segment_info.duration));
    return 0;
}

/** @description: viper conf read api
 *  @param[in] pViperCloudRecorderInfo : viper_config_t pointer
 *  @return: int32_t
 */
int32_t CvrManager::read_viper_config(viper_config_t *pViperCloudRecorderInfo) {
    // Check if the pointer is NULL
    if (pViperCloudRecorderInfo == NULL) {
        RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): NULL pointer passed to read_viper_config!\n", __FUNCTION__, __LINE__);
        return -1;
    }

    // Initialize the memory pointed to by pViperCloudRecorderInfo to zero
    memset(pViperCloudRecorderInfo, 0, sizeof(viper_config_t));

    // Call the readViperConfig function
    if(readViperConfig(pViperCloudRecorderInfo))
    {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read cloud recorder Viper configuration error!\n", __FUNCTION__, __LINE__);
        return -1;
    }

    m_isviperenabled = static_cast<int32_t>(atoi(pViperCloudRecorderInfo->enable));
    if(m_isviperenabled) {
        m_initConfig._uploadURL = m_viperCloudRecorderInfo.url;
        m_initConfig._authToken = m_viperCloudRecorderInfo.auth_token;
    }
    return 0;
}

/** @description: kvs conf read api
 *  @param[in] pKVSCloudRecorderInfo : kvs_provision_info_t pointer
 *  @return: int32_t
 */
int32_t CvrManager::read_kvs_config(kvs_provision_info_t *pKVSCloudRecorderInfo) {
    // Check if the pointer is NULL
    if (pKVSCloudRecorderInfo == NULL) {
        RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): NULL pointer passed to read_kvs_config!\n", __FUNCTION__, __LINE__);
        return -1;
    }

    // Initialize the memory pointed to by pKVSCloudRecorderInfo to zero
    memset(pKVSCloudRecorderInfo, 0, sizeof(kvs_provision_info_t));

    // Call the readViperConfig function
    if(readKVSConfig(pKVSCloudRecorderInfo))
    {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read cloud recorder kvs configuration error!\n", __FUNCTION__, __LINE__);
        return -1;
    }

    m_iskvsenabled = static_cast<int32_t>(atoi(pKVSCloudRecorderInfo->enable));
    if(m_iskvsenabled) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): kvs is enabled!\n", __FUNCTION__, __LINE__);
    } else {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): kvs is disabled!\n", __FUNCTION__, __LINE__);
    }
    return 0;
}

/** @description: Check if audio was enabled by user
 *  @param[in] void
 *  @return: int
 */
void CvrManager::IsUserAudioStatusChanged() {
    char usr_value[8] = {0};
    char *configParam = NULL;
    static audioStatus prev_audioStatus =  m_audioStatus;
    if (RDKC_SUCCESS != rdkc_get_user_setting(CVR_AUDIO_STATUS, usr_value)) {
        configParam = (char*)rdkc_envGet(CVR_AUDIO_STATUS);
    } else {
        configParam = usr_value;
    }

    if(strcmp(configParam, RDKC_TRUE) == 0) {
        m_audioStatus = audioStatus::AUDIO_ENABLED;
        RDK_LOG( RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): setting CVR audio status to enable.\n", __FUNCTION__, __LINE__);
    } else {
        m_audioStatus = audioStatus::AUDIO_DISABLED;
        RDK_LOG( RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): setting CVR audio status to disable.\n", __FUNCTION__, __LINE__);
    }

    if( prev_audioStatus != m_audioStatus ) {
        prev_audioStatus = m_audioStatus;
        if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
            RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): CVR audio is enabled.\n", __FUNCTION__, __LINE__);
            m_frameReader->toggleAudio( audioStatus::AUDIO_ENABLED );
        } else if( audioStatus::AUDIO_DISABLED == m_audioStatus ) {
            RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): CVR audio is disabled.\n", __FUNCTION__, __LINE__);
            m_frameReader->toggleAudio( audioStatus::AUDIO_DISABLED );
        }
        m_frameReader->StopReading();
    }
}

int CvrManager::Init() {
    int rdkc_ret = 1;
    int rdkv_ret = 1;
    char usr_value[8] = {0};
    char *configParam = NULL;
    register_signal_handler();

    // Check camera has polling cvr config from server?
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Wait for xfinity polling config done.Timeout is %d seconds.\n", __FUNCTION__, __LINE__, check_polling_config_timeout);
    while (check_polling_config_timeout > 0 && !m_termFlag)
    {
        if (0 == access(XFINITY_POLLING_SEQ_FILE, F_OK))
        {
            break;
        }
        std::this_thread::sleep_for(std::chrono::seconds(1));
        check_polling_config_timeout --;
    }

    //read cvr configuration
    rdkc_ret = read_cvr_config(&m_cloudRecorderInfo);
    if (0 == rdkc_ret) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Reload Cloud Recorder Info is successful, enable=%d, m_cvrClipDuration=%d!\n", __FUNCTION__,__LINE__, m_iscvrenabled,m_cvrClipDuration);
    }
    else {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Reload Cloud Recorder Info is unsuccessful, enable=%d!\n", __FUNCTION__,__LINE__,m_iscvrenabled);
    }

    // CVR not enabled
    if (m_iscvrenabled == 0) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        return RDKC_FAILURE;
    }
    m_frameReader = std::unique_ptr<H264FrameReader>(new H264FrameReader (m_initConfig));

    //set frame reader callbacks
    m_frameReader->setClipStatusCallback(this);
    if (RDKC_FAILURE == polling_config_init()) {
        RDK_LOG(RDK_LOG_ERROR,"LOG.RDK.CVRPOLL","%s(%d): Error initializing polling config\n", __FUNCTION__, __LINE__);
        return RDKC_FAILURE;
    }

    if( RDKC_SUCCESS != config_init())
    {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Config Manager init fails\n",__FUNCTION__,__LINE__);
        return RDKC_FAILURE;
    }

    if( RDKC_SUCCESS != RFCConfigInit() )
    {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): RFC config Init fails\n", __FUNCTION__, __LINE__);
        return RDKC_FAILURE;
    }

    rtLog_SetLevel(RT_LOG_INFO);
    rtLog_SetOption(rdkLog);

    rtConnection_Create(&ms_connectionSend, "CVR_SEND", "tcp://127.0.0.1:10001");
    rtConnection_Create(&ms_connectionRecv, "CVR_RECV", "tcp://127.0.0.1:10001");
    rtConnection_AddListener(ms_connectionRecv, "RDKC.SMARTTN.STATUS", on_message_smt_TN, NULL);
    rtConnection_AddListener(ms_connectionRecv, "RDKC.CONF.REFRESH", on_message_cvrconf, NULL);

    std::thread rtMessage_recv_thread (receive_rtmessage);
    pthread_setname_np(rtMessage_recv_thread.native_handle(),"rt_recmessage");
    rtMessage_recv_thread.detach();


    //read viper configuration
    rdkv_ret = read_viper_config(&m_viperCloudRecorderInfo);
    if( 0 == rdkv_ret ) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Read Viper configuration successful!\n", __FUNCTION__, __LINE__);
        if(m_isviperenabled) {
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Viper is enabled!\n", __FUNCTION__, __LINE__);
            m_frameProcessor = std::unique_ptr<FMP4FrameProcessor>(new FMP4FrameProcessor (m_initConfig));
            m_frameProcessor->SetClipUploadStatusCallback(this);
        } else {
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Viper is disabled!\n", __FUNCTION__, __LINE__);
        }
    } else {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read Viper configuration error!\n", __FUNCTION__, __LINE__);
    }

    // read kvs configuration
    int32_t kvsRet = read_kvs_config(&m_kvsCloudRecorderInfo);
    if (kvsRet == 0) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Read kvs configuration successful!\n", __FUNCTION__, __LINE__);
        if(m_iskvsenabled) {
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): kvs is enabled!\n", __FUNCTION__, __LINE__);
            m_frameProcessor = std::unique_ptr<KVSFrameProcessor>(new KVSFrameProcessor ());
            m_frameProcessor->SetClipUploadStatusCallback(this);
        } else {
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): kvs is disabled!\n", __FUNCTION__, __LINE__);
        }

    } else {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read kvs configuration error!\n", __FUNCTION__, __LINE__);
    }

    if (RDKC_SUCCESS != rdkc_get_user_setting(CVR_AUDIO_STATUS, usr_value)) {
        configParam = (char*)rdkc_envGet(CVR_AUDIO_STATUS);
    } else {
        configParam = usr_value;
    }

    if(strcmp(configParam, RDKC_TRUE) == 0) {
        m_audioStatus = audioStatus::AUDIO_ENABLED;
        RDK_LOG( RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): setting CVR audio status to enable.\n", __FUNCTION__, __LINE__);
    } else {
        m_audioStatus = audioStatus::AUDIO_DISABLED;
        RDK_LOG( RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): setting CVR audio status to disable.\n", __FUNCTION__, __LINE__);
    }

    m_frameConfig._audioStatus = m_audioStatus;
    m_frameConfig._segmentLength = m_cvrClipDuration;
    m_frameReader->initReader(m_frameConfig);
    m_frameProcessor->InitFrameProcessor(m_frameConfig);

    return RDKC_SUCCESS;
}

void CvrManager::Close() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): CVRManager close call m_iscvrenabled is %d!\n", __FUNCTION__,__LINE__,m_iscvrenabled);
    ms_rtmessageCVRThreadExit = true;
    m_termFlag = 1;
    m_frameReader->closeReader();
    //m_frameProcessor->closeProcessor();
    RFCRelease();
    config_release();
    polling_config_exit();
    rtConnection_Destroy(ms_connectionRecv);
    rtConnection_Destroy(ms_connectionSend);

    if(m_frameReaderThread.joinable()) {
        m_frameReaderThread.join();
    }

    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): reader thread is closed !\n", __FUNCTION__,__LINE__);
    if(m_frameProcessorThread.joinable()) {
        m_frameProcessorThread.join();
    }

    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): CVRManager is closed !\n", __FUNCTION__,__LINE__);
    return ;
}

void CvrManager::Start() {
    int rdkc_ret = 1;
    int rdkv_ret = 1;
    bool isAudioStatusChanged = false;

    // Start reading frames in a thread
    m_frameReaderThread = std::thread (&CvrManager::readFrame,this);
    pthread_setname_np(m_frameReaderThread.native_handle(), "m_frameReaderThread");

    //start processing frames in a thread
    m_frameProcessorThread = std::thread(&CvrManager::processFrame,this);
    pthread_setname_np(m_frameProcessorThread.native_handle(), "m_frameProcessorThread");

    //main thread loop
    while (!m_termFlag) {
        if (m_reloadCVRFlag) {
            rdkc_ret = read_cvr_config(&m_cloudRecorderInfo);
            if (0 == rdkc_ret) {
                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Reload Cloud Recorder Info is successful, enable=%d, m_cvrClipDuration=%d!\n", __FUNCTION__, __LINE__, m_iscvrenabled,m_cvrClipDuration);
                m_frameConfig._audioStatus = m_audioStatus;
                m_frameConfig._segmentLength = m_cvrClipDuration;
                m_frameReader->initReader(m_frameConfig);
            } else {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Reload Cloud Recorder Info is unsuccessful, enable=%d!\n", __FUNCTION__, __LINE__,m_iscvrenabled);
            }
            
            //read viper configuration
            if (m_iscvrenabled) {
                int32_t prevviperstatus = m_isviperenabled;
                rdkv_ret = read_viper_config(&m_viperCloudRecorderInfo);
                if( 0 == rdkv_ret ) {
                    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Reload viper conf is successful!\n", __FUNCTION__, __LINE__);
                    if ( m_isviperenabled != prevviperstatus ) {
                        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): closing cvr as viper status changed from %d to %d !\n", __FUNCTION__, __LINE__,prevviperstatus, m_isviperenabled);
                        std::ofstream flagFile(CVR_TYPECHANGE_FLAG);
                        if (flagFile.is_open()) {
                            flagFile << "";
                            if (flagFile.fail()) {
                                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Failed to write to viper flag !\n", __FUNCTION__, __LINE__);
                            }
                            flagFile.close();
                            if (flagFile.fail()) {
                                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Failed to close viper flag !\n", __FUNCTION__, __LINE__);
                            }
                            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): CVR type change flag was enabled !\n", __FUNCTION__, __LINE__);
                        } else {
                            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Failed to open viper flag for writing!\n", __FUNCTION__, __LINE__);
                        }
                    }
                    if(m_isviperenabled) {
                        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d):  prevviperstatus : %d and  m_isviperenabled : %d !\n", __FUNCTION__, __LINE__,prevviperstatus, m_isviperenabled);
                        m_frameProcessor->updateFrameProcessorConfig(m_initConfig);
                    }
                } else {
                    RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Reload viper conf failed!\n", __FUNCTION__, __LINE__);
                }
            }
            m_reloadCVRFlag = 0;
        }
        //check if audio was enabled
        IsUserAudioStatusChanged();
        // CVR not enabled
        if (m_iscvrenabled == 0) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            break;
        }
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }
}

void CvrManager::readFrame() {
    RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d) : CvrManager duration is %d \n", __FUNCTION__, __LINE__, m_cvrClipDuration);
    while (!m_termFlag ) {
        // Start reading frames
        m_frameReader->StartReading();
    }
}

void CvrManager::processFrame() {
    //loop to start frame processing
    while (!m_termFlag) {
        //Below call blocks on next frame available
        EncodedFrame encodedFrame = m_frameReader->getFrame();
        RDK_LOG( RDK_LOG_TRACE1, "LOG.RDK.CVR", "%s(%d) : in CvrManager::processFrame after getFrame call \n", __FUNCTION__, __LINE__ );
        m_frameProcessor->ProcessFrame(std::move(encodedFrame));
    }
}

void CvrManager::receive_rtmessage() {
    while(!ms_rtmessageCVRThreadExit) {
        rtError err = rtConnection_Dispatch(ms_connectionRecv);
        rtLog_Debug("dispatch:%s", rtStrError(err));
        if (err != RT_OK) {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error receiving msg via rtmessage\n",__FUNCTION__,__LINE__);
        }
        std::this_thread::sleep_for(std::chrono::microseconds(10000));
    }
}

void CvrManager::onUploadResult(const std::string& cvrRecName, uploadStatus uploadstatus) {
    std::string clipName = getClipName(cvrRecName);
    RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): Notifying the upload status for the file %s is %s\n",__FUNCTION__, __LINE__, cvrRecName.c_str(),clipName.c_str());
    if ( uploadstatus == uploadStatus::UPLOAD_SUCCESS ) {
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): clip Upload Successful - %s\n", __FUNCTION__, __LINE__, clipName.c_str());
        notify_smt_TN_uploadStatus(ClipUploadStatus::CVR_UPLOAD_OK, clipName.c_str());
    } else if ( uploadstatus == uploadStatus::UPLOAD_FAILURE ) {
        RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): clip Upload Failed - %s\n", __FUNCTION__, __LINE__, clipName.c_str());
        notify_smt_TN_uploadStatus(ClipUploadStatus::CVR_UPLOAD_FAIL, clipName.c_str());
    }

    //remove uploaded file from filesystem
    if(m_isviperenabled) {
        if (std::remove(cvrRecName.c_str()) != 0) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Error deleting file %s\n", __FUNCTION__, __LINE__, cvrRecName.c_str());
        } else {
            RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): Deleted file %s\n", __FUNCTION__, __LINE__, cvrRecName.c_str());
        }
    }
}

void CvrManager::onClipFragmentStatusChange(const std::string& cvrRecName, ClipStatus status) {
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d):  clip fragment sttaus is %s, %d\n",__FUNCTION__, __LINE__, cvrRecName.c_str(), status);
    if( status == ClipStatus::CVR_CLIP_GEN_PAUSED ) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): clip upload paused\n",__FUNCTION__, __LINE__);
        if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
            RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): CVR audio is enabled.\n", __FUNCTION__, __LINE__);
            m_frameProcessor->toggleAudio( audioStatus::AUDIO_ENABLED );
            m_frameReader->ResumeReading();
        } else if( audioStatus::AUDIO_DISABLED == m_audioStatus ) {
            RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): CVR audio is disabled.\n", __FUNCTION__, __LINE__);
            m_frameProcessor->toggleAudio( audioStatus::AUDIO_DISABLED );
            m_frameReader->ResumeReading();
        }
    } else if( status == ClipStatus::CVR_CLIP_GEN_RESUMED ) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): clip upload resumed\n",__FUNCTION__, __LINE__);
    }
    notify_smt_TN_clipStatus(status, cvrRecName.c_str());
}

void CvrManager::on_message_smt_TN(rtMessageHeader const* hdr, uint8_t const* buff, uint32_t n, void* closure) {
    char const*  status = NULL;

    rtConnection con = (rtConnection) closure;

    rtMessage req;
    rtMessage_FromBytes(&req, buff, n);

    char* tempbuff = NULL;
    uint32_t buff_length = 0;

    rtMessage_ToString(req, &tempbuff, &buff_length);
    rtLog_Debug("Req : %.*s", buff_length, tempbuff);
    free(tempbuff);

    rtMessage_GetString(req, "status", &status);

    RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVR","(%s):%d smart thumbnail status: %s\n", __FUNCTION__, __LINE__, status);

    if(!strcmp(status, "start")) {
        ms_smartTnEnabled = true;
        RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVR","(%s):%d smart thumbnail value set to TRUE : %d\n", __FUNCTION__, __LINE__, ms_smartTnEnabled);
    } else {
        ms_smartTnEnabled = false;
        RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVR","(%s):%d smart thumbnail value set to FALSE : %d\n", __FUNCTION__, __LINE__, ms_smartTnEnabled);
    }

    rtMessage_Release(req);
}

void CvrManager::on_message_cvrconf(rtMessageHeader const* hdr, uint8_t const* buff, uint32_t n, void* closure)
{
    char const*  status = NULL;
    char const*  config = NULL;
    rtConnection con = (rtConnection) closure;
    rtMessage req;
    rtMessage_FromBytes(&req, buff, n);
    char* tempbuff = NULL;
    uint32_t buff_length = 0;
    rtMessage_ToString(req, &tempbuff, &buff_length);
    rtLog_Debug("Req : %.*s", buff_length, tempbuff);
    free(tempbuff);
    rtMessage_GetString(req, "status", &status);
    rtMessage_GetString(req, "config", &config);
    RDK_LOG(RDK_LOG_INFO,"LOG.RDK.CVR","(%s):%d status:%s, config:%s\n", __FUNCTION__, __LINE__, status,config);
    if( (!strcmp(status, "refresh")) && ( (!strcmp(config, VIPER_CONFIG_FILE)) || (!strcmp(config, CLOUDRECORDER_CONFIG_FILE)) ) ) {
        m_reloadCVRFlag = 1;
    }
    rtMessage_Release(req);
}

void CvrManager::notify_smt_TN_uploadStatus(ClipUploadStatus status, const char* upload_fname) {
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): upload file base name:%s\n",__FUNCTION__, __LINE__, upload_fname);
    rtMessage msg;
    rtMessage_Create(&msg);
    rtMessage_SetInt32(msg, "status", static_cast<int32_t>(status));
    rtMessage_SetString(msg, "uploadFileName", upload_fname);
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): Sending CVR upload status to smart thumbnail, status code:%d\n",__FUNCTION__, __LINE__, status);
    rtError err = rtConnection_SendMessage(ms_connectionSend, msg, "RDKC.CVR.UPLOAD.STATUS");
    rtLog_Debug("SendRequest:%s", rtStrError(err));
    if (err != RT_OK) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d) Error sending msg via rtmessage\n", __FUNCTION__,__LINE__);
    }
    rtMessage_Release(msg);
}

void CvrManager::notify_smt_TN_clipStatus(ClipStatus status, const char* clip_name) {
    if(!clip_name) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Empty clip name!!\n", __FUNCTION__, __LINE__);
        return;
    }

    rtMessage msg;
    rtMessage_Create(&msg);
    rtMessage_SetInt32(msg, "clipStatus", static_cast<int32_t>(status));
    rtMessage_SetString(msg, "clipname", clip_name);

    rtError err = rtConnection_SendMessage(ms_connectionSend, msg, "RDKC.CVR.CLIP.STATUS");
    rtLog_Debug("SendRequest:%s", rtStrError(err));

    if (err != RT_OK) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d) Error sending msg via rtmessage\n", __FUNCTION__,__LINE__);
    }
    rtMessage_Release(msg);
}

void CvrManager::signal_handler(int s) {
    if (SIGUSR1 == s) {
        m_reloadCVRFlag = 1;
    } else if( SIGTERM == s) {
        m_termFlag = 1;
    } else if (SIGINT == s) {
        m_termFlag = 1;
    }
}

void CvrManager::register_signal_handler(void) {
    signal(SIGUSR1,signal_handler);
    signal(SIGTERM,signal_handler);
    signal(SIGINT,signal_handler);
}
