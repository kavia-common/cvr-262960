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
#include "H264FrameReader.h"
#include <fcntl.h>
#include <chrono>
#include "telemetry_busmessage_sender.h"


//static variables
int H264FrameReader::ms_hwtimerFD = 0;

H264FrameReader::H264FrameReader(const _InitConfig initConfig ) : m_initConfig(initConfig),
    m_readframe(true),
    m_isRunning(true),
    m_initFlag(0),
    m_segmentLength(0),
    m_closeReaderFlag(0),
    m_avFlag(0),
    m_streamError(0),
    m_videoFrame(NULL),
    m_videoKeyFrame(NULL),
    m_videoframeNumber(0),
    m_audioframeNumber(0),
    m_frameNumber(0),
    m_streamid(DEF_CVR_CHANNEL),
    m_clipDumpFile(NULL)
    {
        m_videoFrame = NULL;
    }

    apiStatus H264FrameReader:: initReader(const frameConfig& readerConfig) {
    m_segmentLength = readerConfig._segmentLength;
    m_audioStatus = readerConfig._audioStatus;
    // Init hwtimer, we need a timestamp which from the same source of video/audio frame timestamp
    ms_hwtimerFD = H264FrameReader::amba_hwtimer_init();
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): amba_hwtimer_init success m_segmentLength is %d\n", __FUNCTION__, __LINE__,m_segmentLength);
    if (ms_hwtimerFD < 0)
    {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): amba_hwtimer_init error\n", __FUNCTION__, __LINE__);
            return apiStatus::API_FAILURE;
    }
    return apiStatus::API_SUCCESS;
}

void H264FrameReader::toggleAudio(audioStatus val) {
    if ( m_audioStatus != val ) {
        m_audioStatus = val;
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): toggleAudio status is %d\n", __FUNCTION__, __LINE__,m_audioStatus);
    }
}

void H264FrameReader::initAudioStream()
{
    m_avFlag |= XSTREAM_AUDIO_FLAG;
    m_streamid |= 0x10;
    m_streamFD = m_objConsumer.StreamInit( m_streamid, FORMAT_H264, XSTREAM_AUDIO_FLAG ); //Audio
    if ( m_streamFD < 0 ) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR", "%s(%d): Invalid socket fd 0x%x, audio stream initialization failed \n", __FUNCTION__, __LINE__, m_streamFD);
        m_avFlag &= ~XSTREAM_AUDIO_FLAG;
        t2_event_d("CVR_ERR_AudioStreamInitFail", 1);
    }
    else {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): Audio Stream initialization success \n", __FUNCTION__, __LINE__);
        t2_event_d("CVR_INFO_AudioStreamInitSuccess", 1);
    }
}

void H264FrameReader::closeAudioStream()
{
    m_streamid = DEF_CVR_CHANNEL;

    if(m_avFlag & XSTREAM_AUDIO_FLAG) {
        if (m_streamFD > 0) {
            if( 0 != m_objConsumer.StreamClose(m_streamFD, XSTREAM_AUDIO_FLAG)) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR", "%s(%d): Audio stream close failed\n", __FUNCTION__, __LINE__);
                t2_event_d("CVR_ERR_AudioStreamCloseFail", 1);
            }
            else {
                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): Audio stream close success\n", __FUNCTION__, __LINE__);
                t2_event_d("CVR_INFO_AudioStreamCloseSuccess", 1);
            }
        }
        m_avFlag &= ~XSTREAM_AUDIO_FLAG;
    }
}


void H264FrameReader:: closeConsumer() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): closeConsumer start\n", __FUNCTION__, __LINE__);
    if (m_streamFD > 0) {
        if( 0 != m_objConsumer.StreamClose(m_streamFD, (m_avFlag & XSTREAM_AV_FLAG_MASK)) ){
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR", "%s(%d): Stream Close failed\n", __FUNCTION__, __LINE__);
            t2_event_d("CVR_ERR_StreamCloseFail", 1);
        }
        else {
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): Stream Close success\n", __FUNCTION__, __LINE__);
            t2_event_d("CVR_INFO_StreamCloseSuccess", 1);
        }

        if(m_videoKeyFrame) {
            free(m_videoKeyFrame);
            m_videoKeyFrame = NULL;
        }

        m_streamFD = -1;
        m_videoFrame = NULL;

        m_avFlag &= ~XSTREAM_AUDIO_FLAG;
        m_avFlag &= ~XSTREAM_VIDEO_FLAG ;
    }
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): closeConsumer end\n", __FUNCTION__, __LINE__);
}

void H264FrameReader:: closeReader() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): closeReader start\n", __FUNCTION__, __LINE__);
    m_closeReaderFlag = 1;
    //sleep(2);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    closeConsumer();

    // Close hwtimer
    H264FrameReader::amba_hwtimer_exit(ms_hwtimerFD);
    ms_hwtimerFD = -1;
    m_isRunning = false;
    m_frameAvailable.notify_one();
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): closeReader end\n", __FUNCTION__, __LINE__);
}

void H264FrameReader::SetFrameAvailabeCallback(ICvrFrameAvailableCallback* frameAvailabecallback) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): SetFrameAvailabeCallback call\n", __FUNCTION__, __LINE__);
    m_frameAvailabeCallback = frameAvailabecallback;
}

void H264FrameReader::setClipStatusCallback(ICvrClipStatusCallback* statusCallback) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): setStatusCallback call\n", __FUNCTION__, __LINE__);
    m_statusCallback = statusCallback;
}

// Function to get the next frame from the queue
EncodedFrame H264FrameReader::getFrame() {
    std::unique_lock<std::mutex> lock(m_queueMutex);
    
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): waiting on lock for queue \n", __FUNCTION__, __LINE__);
    // Wait until a frame is available or exit if signaled to stop
    m_frameAvailable.wait(lock, [this] { return (!m_encodedFrameQueue.empty() || !m_isRunning); });
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): After wait on lock for queue \n", __FUNCTION__, __LINE__);

    if (!m_encodedFrameQueue.empty()) {
        // Get the next frame from the queue and process it
        /* Process the frame */
        EncodedFrame encodedFrame = std::move(m_encodedFrameQueue.front());
        m_encodedFrameQueue.pop();
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): After popping encoded frame from queue\n", __FUNCTION__, __LINE__);

        if(m_initConfig._isFrameDumpEnabled) {
            if( VideoAudioframeType::AUDIO_FRAME == encodedFrame.frameType ) {
                size_t data_bytes = 0;
                m_clipDumpFile.write(reinterpret_cast<const char*> (encodedFrame.frame.get()->frameData), encodedFrame.frame.get()->frameSize);
                // Checking if the write operation was successful
                if (m_clipDumpFile.fail()) {
                    RDK_LOG( RDK_LOG_ERROR, "LOG.RDK.CVR","%s(%d) Failed to write data in getFrame!\n", __FUNCTION__, __LINE__);
                } else {
                    // Determining the number of bytes written
                    std::streampos bytesWritten = m_clipDumpFile.tellp();
                    RDK_LOG( RDK_LOG_TRACE1, "LOG.RDK.CVR","%s(%d) bytes written in getFrame: %d!\n", __FUNCTION__, __LINE__, bytesWritten);
                }
            }
        }
        return encodedFrame;
    }
}

// Function to signal the reader to stop
void H264FrameReader::StopReading() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): StopReading call \n", __FUNCTION__, __LINE__);
    std::lock_guard<std::mutex> lock(m_frameReadMutex);
    m_readframe = false;
}

// Function to signal the reader to stop
void H264FrameReader:: ResumeReading() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): Resume Frame Read call \n", __FUNCTION__, __LINE__);
    std::lock_guard<std::mutex> lock(m_frameReadMutex);
    m_readframe = true;
    m_framereadCV.notify_one();
}

void H264FrameReader::pushFrameInQueue(frameInfoH264* consumerFrameInfo,bool isEOF)  {
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): pushFrameInQueue Enter\n", __FUNCTION__, __LINE__);

    //construct encoded frame object from consumerFrameInfo
    EncodedFrame encodedFrame;
    memset(&encodedFrame, 0, sizeof(encodedFrame));
    bool isVideo = false;
    int minAudioPacketDuraionDiff = 15;
    static uint64_t s_lastvideoframepts = 0;
    static uint64_t s_lastaudioframepts = 0;
    static uint64_t s_lastaudiopacketduration = 0;
    static bool islastPacketAudio = false;

    encodedFrame.frameWidth = consumerFrameInfo->width;
    encodedFrame.frameHeight = consumerFrameInfo->height;
    encodedFrame.frameTimestamp = consumerFrameInfo->frame_timestamp;

    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): consumerFrameInfo->pic_type : %d\n", __FUNCTION__, __LINE__,consumerFrameInfo->pic_type);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): consumerFrameInfo->width : %d\n", __FUNCTION__, __LINE__,consumerFrameInfo->width);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): consumerFrameInfo->height : %d\n", __FUNCTION__, __LINE__,consumerFrameInfo->height);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): consumerFrameInfo->frame_size : %d\n", __FUNCTION__, __LINE__,consumerFrameInfo->frame_size);

    switch (consumerFrameInfo->pic_type) {
        case IAV_PIC_TYPE_IDR_FRAME:
            encodedFrame.frameType = VideoAudioframeType::VIDEO_IDR_FRAME;
            isVideo = true;
            break;
        case IAV_PIC_TYPE_I_FRAME:
            encodedFrame.frameType = VideoAudioframeType::VIDEO_I_FRAME;
            isVideo = true;
            break;
        case IAV_PIC_TYPE_P_FRAME:
            encodedFrame.frameType = VideoAudioframeType::VIDEO_P_FRAME;
            isVideo = true;
            break;
        case IAV_PIC_TYPE_B_FRAME:
            encodedFrame.frameType = VideoAudioframeType::VIDEO_B_FRAME;
            isVideo = true;
            break;
        default:
            break;
    }

    if (STREAM_TYPE_AAC == m_videoFrame->stream_type) {
        encodedFrame.frameType = VideoAudioframeType::AUDIO_FRAME;
        isVideo = false;
    }

    encodedFrame.frameNumber = m_frameNumber;
    if (isVideo) {
        encodedFrame.frameRate = DEFAULT_FRAME_RATE; //TBD - don't hardcode get from stream ID info
        encodedFrame.videoframeNumber = static_cast<uint32_t>(m_videoframeNumber);
        m_videoframeNumber++;
        m_frameNumber++;
        encodedFrame.frameArmPTS = consumerFrameInfo->arm_pts;
        s_lastvideoframepts = encodedFrame.frameArmPTS;
        islastPacketAudio = false;
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): VIDEO encodedFrame.frameTimestamp : %lld\n", __FUNCTION__, __LINE__,encodedFrame.frameArmPTS);
    } else {
        encodedFrame.audioSampleRate  = DEFAULT_AUDIO_SAMPLE_RATE; //TBD - don't hardcode get from stream ID info
        encodedFrame.audioframeNumber = static_cast<uint32_t>(m_audioframeNumber);
        m_audioframeNumber++;
        m_frameNumber++;
        // Calculate AAC packet PTS based on video PTS and duration
        uint64_t packet_duration = static_cast<uint64_t> ( (consumerFrameInfo->frame_size * DEFAULT_TIME_SCALE) / DEFAULT_AUDIO_BIT_RATE );
        encodedFrame.frameArmPTS = s_lastvideoframepts + packet_duration;
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): AUDIO packet_duration : %lld\n", __FUNCTION__, __LINE__,packet_duration);
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): AUDIO encodedFrame.frameTimestamp : %lld\n", __FUNCTION__, __LINE__,encodedFrame.frameArmPTS);
        if( encodedFrame.frameArmPTS  <= s_lastaudioframepts ) {
            RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): Dropping audio packet as packet timestamp is less or equal to last audio frame timestamp\n", __FUNCTION__, __LINE__);
            s_lastaudioframepts = encodedFrame.frameArmPTS;
            s_lastaudiopacketduration = packet_duration;
            return;
        }
        uint64_t packetdurationdiff  = (packet_duration > s_lastaudiopacketduration) ? packet_duration - s_lastaudiopacketduration : s_lastaudiopacketduration - packet_duration;
        if  ( ( true == islastPacketAudio ) && ( packetdurationdiff <= minAudioPacketDuraionDiff ) ) {
            RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): Dropping audio packet as difference is less than threshold \n", __FUNCTION__, __LINE__);
            s_lastaudioframepts = encodedFrame.frameArmPTS;
            s_lastaudiopacketduration = packet_duration;
            return;
        }
        s_lastaudioframepts = encodedFrame.frameArmPTS;
        s_lastaudiopacketduration = packet_duration;
        islastPacketAudio = true;
    }

    if(isEOF) {
        encodedFrame.frameType = VideoAudioframeType::VIDEO_EOF;
    }
    encodedFrame.clipName = m_clipName;

    //frame data
    encodedFrame.frame = std::unique_ptr<AVCVRFrame>(new AVCVRFrame ( (consumerFrameInfo->frame_ptr),consumerFrameInfo->frame_size) );

    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): Before pushing frame in queue \n", __FUNCTION__, __LINE__);
    {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        m_encodedFrameQueue.push(std::move(encodedFrame));
    }

    // Notify waiting threads that a new frame is available
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): Notify after pushing data in queue\n", __FUNCTION__, __LINE__);
    m_frameAvailable.notify_one();
}

void H264FrameReader:: generateClipName() {
    std::time_t now = std::time(nullptr);
    std::tm* tv = std::gmtime(&now);
    std::ostringstream osClipName;
    osClipName << std::put_time(tv, "%Y%m%d%H%M%S");
    m_clipName.clear();
    m_clipName = osClipName.str();
}

apiStatus H264FrameReader::StartReading() {
    uint8_t streamInitErrorCount = 0;
    int8_t ret_videoStreamConfig = -1;
    int8_t ccode = 0;
    uint32_t idrFrameCount = 0;
    uint32_t pFrameCount = 0;
    uint32_t bFrameCount = 0;
    uint32_t audioFrameCount = 0;
    uint32_t totalFramesinClip = 0;
    bool isIFrameAvailable = false;
    apiStatus readStatus = apiStatus::API_SUCCESS;
    struct timespec start_t;
    static audioStatus prev_audioStatus =  m_audioStatus;

    while ( !m_closeReaderFlag ) {
        // close stream cases
        if (m_initFlag) {
            if (false == m_readframe) {
                if (prev_audioStatus != m_audioStatus) {
                    prev_audioStatus = m_audioStatus;
                    if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
                        RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): opening audio stream since audio is enabled.\n", __FUNCTION__, __LINE__);
                        initAudioStream();
                    } else if( audioStatus::AUDIO_DISABLED == m_audioStatus ) {
                        RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): closing audio stream since audio is disabled.\n", __FUNCTION__, __LINE__);
                        closeAudioStream();
                    }
                }
                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): waiting for resume read frame signal : %d!\n", __FUNCTION__,__LINE__, m_avFlag);
                std::this_thread::sleep_for(std::chrono::seconds(1));
                m_statusCallback->onClipFragmentStatusChange(m_clipName,ClipStatus::CVR_CLIP_GEN_PAUSED);
                std::unique_lock<std::mutex> lock(m_frameReadMutex);
                RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): waiting on frame read \n", __FUNCTION__, __LINE__);
                // Wait until a frame is available or exit if signaled to stop
                m_framereadCV.wait(lock, [this] { return m_readframe; });
            } else if (m_streamError) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Closing stream due to local stream error m_avFlag: %d!\n", __FUNCTION__,__LINE__, m_avFlag);
                closeConsumer();
                m_initFlag = 0;
                m_streamError = 0;
                isIFrameAvailable = false;
                std::this_thread::sleep_for(std::chrono::seconds(1));
                continue;
            }
        }

        RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): m_initFlag : %d\n", __FUNCTION__, __LINE__,m_initFlag);

        // Init connection with consumer
        if (0 == m_initFlag) {
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): H264FrameReader Init start\n", __FUNCTION__, __LINE__ );

            if( NULL == m_videoKeyFrame ) {
                m_videoKeyFrame = (frameInfoH264 *)malloc(sizeof(frameInfoH264));
                memset(m_videoKeyFrame, 0, sizeof(frameInfoH264));
            }
            m_avFlag = XSTREAM_VIDEO_FLAG ;       // Video is must
            m_avFlag |= RDKC_STREAM_FLAG_PADDING;    // Padding is must
            m_avFlag |= RDKC_STREAM_FLAG_ABSTIMESTAMP;

            int avflag = XSTREAM_VIDEO_FLAG;
            if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
                m_avFlag |= XSTREAM_AUDIO_FLAG ;
                avflag = (XSTREAM_VIDEO_FLAG | XSTREAM_AUDIO_FLAG);
                m_streamid |= 0x10; //Default audio channel is 1.
            } else {
                avflag &= ~XSTREAM_AUDIO_FLAG;
            }
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d):  avflag : %d m_streamid : %d \n", __FUNCTION__, __LINE__, avflag, m_streamid );
            m_streamFD = m_objConsumer.StreamInit( m_streamid, FORMAT_H264, avflag );
            if ( m_streamFD < 0 ) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR", "%s(%d): Invalid socket fd 0x%x, stream initialization failed \n", __FUNCTION__, __LINE__, m_streamFD);
                readStatus = apiStatus::API_FAILURE;
            }
            else {
                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): Stream(%d) initialization success avflag = %d \n", __FUNCTION__, __LINE__, m_streamFD, avflag);
                readStatus = apiStatus::API_SUCCESS;
            }

            m_videoFrame = NULL;
            m_videoFrame = m_objConsumer.GetH264FrameContainer();
            if(NULL == m_videoFrame) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR", "%s(%d): Error in retrieving the H264 frame container \n", __FUNCTION__, __LINE__);
                return apiStatus::API_FAILURE;
            }

            if( apiStatus::API_FAILURE == readStatus) {
                streamInitErrorCount++;
                if( 0 == (streamInitErrorCount % 5) ) {
                    RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): init local stream for read video frame error. Retry Count %d\n", __FUNCTION__, __LINE__, streamInitErrorCount);
                }
                std::this_thread::sleep_for(std::chrono::seconds(1));
                continue;
            }

            memset(&m_videoConfig, 0, sizeof (stream_hal_stream_config));
            ret_videoStreamConfig = static_cast<int8_t>(m_objConsumer.GetStreamConfig((m_streamid & VIDEO_MASK), &m_videoConfig));
            if( ret_videoStreamConfig < 0 ) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error in retreving video stream configuration for stream %d \n", __FUNCTION__, __LINE__, (m_streamid & 0x0F) );
            }

            streamInitErrorCount = 0; //Resetting the streamInitErrorCount as StreamInit is success
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Init local stream for read video frame success, m_avFlag: %d!\n", __FUNCTION__, __LINE__, m_avFlag);

            m_initFlag = 1;
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): CVR init succesfull!\n", __FUNCTION__, __LINE__);
        }

        // wait for I frame
        while  ( !m_closeReaderFlag && ( false == isIFrameAvailable ) ) {
            ccode = static_cast<uint8_t>(m_objConsumer.ReadFrame( m_streamid, FORMAT_H264, m_videoFrame ));
            RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): video frame pic type : %u ccode : %d\n", __FUNCTION__, __LINE__, m_videoFrame->pic_type,ccode);

            if (ccode < 0) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read frame error!\n", __FUNCTION__, __LINE__);
                t2_event_d("CVR_ERR_FrameRead", 1);
                m_streamError = 1;
                break;
            }
            else if (ccode) {
                usleep(10000);
                streamInitErrorCount++;
                // if we dont get the Iframe within 3 seconds, then exit the loop
                if ( streamInitErrorCount > (3*1000) ) {
                    RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read first I frame error!\n", __FUNCTION__, __LINE__);
                    m_streamError = 1;
                    break;
                }
                continue;
            }else {
                if(IAV_PIC_TYPE_IDR_FRAME == m_videoFrame->pic_type || IAV_PIC_TYPE_I_FRAME == m_videoFrame->pic_type)
                {
                    RDK_LOG( RDK_LOG_INFO, "LOG.RDK.CVR","%s(%d): Got the first I Frame, m_streamFD %d \n", __FUNCTION__, __LINE__, m_streamFD);
                    isIFrameAvailable = true;
                }
                else {
                    RDK_LOG( RDK_LOG_DEBUG, "LOG.RDK.CVR","Frame obtained is not an I Frame \n");
                    usleep(10000);
                    continue;
                }

                //gettimeofday(&start_t,NULL);
                clock_gettime(CLOCK_REALTIME, &start_t);
                m_firstFrameTS = m_videoFrame->frame_timestamp;
                memcpy(m_videoKeyFrame, m_videoFrame, sizeof(frameInfoH264));

                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): m_firstFrameTS=%lu\n", __FUNCTION__, __LINE__, m_firstFrameTS);
                break;
            }
        }
        streamInitErrorCount = 0; // Resetting the error count as we got the Iframe

        // If local stream error, continue
        if(1 == m_streamError) {
            sleep(1);
            continue;
        }

        generateClipName();
        RDK_LOG( RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d) :clip name is %s\n", __FUNCTION__, __LINE__ ,m_clipName.c_str());

        if(m_initConfig._isFrameDumpEnabled) {            
            // Create an output string stream
            std::ostringstream osClipdump;

            // Format the string using the stream
            osClipdump << FRAME_DUMP_PATH << '/' << m_clipName << ".aac";
            m_clipDumpPath = osClipdump.str();
            m_clipDumpFile.open(m_clipDumpPath, std::ios::binary); // std::ios::binary for binary mode
            if (!m_clipDumpFile.is_open()) {
                RDK_LOG( RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d) :open video file open error\n", __FUNCTION__, __LINE__ );
                return apiStatus::API_FAILURE;
            }
        }

        m_statusCallback->onClipFragmentStatusChange(m_clipName,ClipStatus::CVR_CLIP_GEN_START);
        if (isIFrameAvailable) {
            RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): Initialize clip creation, m_avFlag=%d!\n", __FUNCTION__, __LINE__, m_avFlag);
            m_avFlag |= RDKC_STREAM_FLAG_ABSTIMESTAMP;
            m_frameNumber = 0;
            m_videoframeNumber = 0;
            m_audioframeNumber = 0;
            idrFrameCount++;
            isIFrameAvailable = false;
            pushFrameInQueue(m_videoKeyFrame);
        }

        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): Before Inner while loop to check segment length !\n", __FUNCTION__, __LINE__);
        uint32_t segmentlength = m_segmentLength;
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): segmentlength is %d!\n", __FUNCTION__, __LINE__,segmentlength);

        while (!m_closeReaderFlag && ((long)(segmentlength*1000 - compareTimestamp(amba_hwtimer_msec(ms_hwtimerFD), m_firstFrameTS)) > 20) ) {
            RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): Inside Inner while loop to check segment length !\n", __FUNCTION__, __LINE__);
            if ( m_streamError) {
                break;
            }
    
            ccode = static_cast<uint8_t>(m_objConsumer.ReadFrame( m_streamid, FORMAT_H264, m_videoFrame ));
            if (ccode < 0) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read frame error!\n", __FUNCTION__, __LINE__);
                m_streamError = 1;
                break;
            }
            else if (0 == ccode) {
                if ((IAV_PIC_TYPE_IDR_FRAME == m_videoFrame->pic_type || IAV_PIC_TYPE_I_FRAME == m_videoFrame->pic_type)
                        && (long)(segmentlength*1000 - compareTimestamp(amba_hwtimer_msec(ms_hwtimerFD), m_firstFrameTS) < 150)) {
                    //This I frame is almost at the end of clip file, we'll keep it, to write into next clip file.
                    isIFrameAvailable = true;
                    clock_gettime(CLOCK_REALTIME, &start_t);
                    m_firstFrameTS = m_videoFrame->frame_timestamp;
                    memcpy(m_videoKeyFrame, m_videoFrame, sizeof(frameInfoH264));
                    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): m_firstFrameTS_iframe_clipend=%lu\n", __FUNCTION__, __LINE__, m_firstFrameTS);
                    break;
                }
                if ( false == isIFrameAvailable ) {
                    pushFrameInQueue(m_videoFrame);

                    if ((IAV_PIC_TYPE_IDR_FRAME == m_videoFrame->pic_type || IAV_PIC_TYPE_I_FRAME == m_videoFrame->pic_type) ) {
                        idrFrameCount++;
                    } else if (IAV_PIC_TYPE_P_FRAME == m_videoFrame->pic_type) {
                        pFrameCount++;
                    } else if(IAV_PIC_TYPE_B_FRAME == m_videoFrame->pic_type) {
                        bFrameCount++;
                    } else if (STREAM_TYPE_AAC == m_videoFrame->stream_type) {
                        audioFrameCount++;
                    }
                }
            }
            else if (ccode) {
                usleep(10000);
                continue;
            }
        }

        //file length reached but we haven't got an I frame. This is to look for a coming I frame.   
        if ( false == isIFrameAvailable )  {
            if (m_streamError) {
                break;
            }

            while ( !m_closeReaderFlag ) {
                RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): m_objConsumer.ReadFrame - 3 !\n", __FUNCTION__, __LINE__);

                ccode = static_cast<uint8_t>(m_objConsumer.ReadFrame(m_streamid, FORMAT_H264, m_videoFrame));
                if (ccode < 0) {
                    RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Read frame error!\n", __FUNCTION__, __LINE__);
                    m_streamError = 1;
                    break;
                }
                else if (ccode) {
                    usleep(10000);
                    continue;
                } else {
                    if (IAV_PIC_TYPE_IDR_FRAME == m_videoFrame->pic_type || IAV_PIC_TYPE_I_FRAME == m_videoFrame->pic_type)
                    {
                        isIFrameAvailable = true;
                        clock_gettime(CLOCK_REALTIME, &start_t);
                        m_firstFrameTS = m_videoFrame->frame_timestamp;
                        memcpy(m_videoKeyFrame, m_videoFrame, sizeof(frameInfoH264));
                        RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): m_firstFrameTS_iframe=%lu\n", __FUNCTION__, __LINE__, m_firstFrameTS);
                        break;
                    }
                    if ( false == isIFrameAvailable ) {
                        pushFrameInQueue(m_videoFrame);

                        //save audio frame with timestamp less than m_firstFrameTS, else continue
                        if ((STREAM_TYPE_AAC == m_videoFrame->stream_type) && (m_videoFrame->frame_timestamp + AUDIO_DURATION > m_firstFrameTS)) {
                            continue;
                        }

                        if ((IAV_PIC_TYPE_IDR_FRAME == m_videoFrame->pic_type || IAV_PIC_TYPE_I_FRAME == m_videoFrame->pic_type) ) {
                            idrFrameCount++;
                        } else if (IAV_PIC_TYPE_P_FRAME == m_videoFrame->pic_type) {
                            pFrameCount++;
                        } else if(IAV_PIC_TYPE_B_FRAME == m_videoFrame->pic_type) {
                            bFrameCount++;
                        } else if (STREAM_TYPE_AAC == m_videoFrame->stream_type) {
                            audioFrameCount++;
                        }
                    }
                }
            }
        }

        if(static_cast<int8_t>(apiStatus::API_FAILURE) != ret_videoStreamConfig) {
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): CVR configuration: StreamID Resolution(W*H) FrameRate BitRate %d %d*%d %d %d \n", __FUNCTION__, __LINE__, (m_streamid & VIDEO_MASK), m_videoConfig.width, m_videoConfig.height, m_videoConfig.frame_rate, m_videoConfig.bit_rate);
        }

        totalFramesinClip = idrFrameCount + pFrameCount + bFrameCount + audioFrameCount;
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): %s clip frame stats :  idrFrameCount : %d, pFrameCount : %d, bFrameCount : %d, audioFrameCount : %d, totalFramesinClip : %d\n"
                            , __FUNCTION__, __LINE__,m_clipName.c_str(), idrFrameCount,pFrameCount,bFrameCount,audioFrameCount, totalFramesinClip);
        idrFrameCount = 0;
        pFrameCount = 0;
        bFrameCount = 0;
        audioFrameCount = 0;
        totalFramesinClip = 0;
        //strcpy(fileName, m_clipName);

        if(m_initConfig._isFrameDumpEnabled) {
            m_clipDumpFile.close();
        }

        //if local stream error is met while creating clip discard the clip sine it's an incomplete ts clip
        if( 0 == m_streamError ) {
            m_statusCallback->onClipFragmentStatusChange(m_clipName,ClipStatus::CVR_CLIP_GEN_END);
            //special frame to indicate end of fragment
            pushFrameInQueue(m_videoFrame,true);
        }
    }
}

/**
* @description: compare timestamps.
* @param[in]  : new_ts - New timestamp
* @param[in]  : old_ts - old timestamp
* @return     : ts difference
*/
unsigned int H264FrameReader::compareTimestamp(unsigned int new_ts, unsigned int old_ts)
{
    if(new_ts <  old_ts)
        return (0xffffffff - old_ts + new_ts);
    else
        return (new_ts - old_ts);
}

/** @description: amba timer init
 *  @param[in] void
 *  @return: int-file descriptor
 */
int H264FrameReader::amba_hwtimer_init(void)
{
    int fd = -1;
    if((fd = open(HW_TIMER, O_RDONLY)) < 0) {
        perror("open");
        return -1;
    }
    return fd;
}

/** @description: exit 
 *  @param[in] :  int - fd file descriptor
 *  @return: void
 */
void H264FrameReader::amba_hwtimer_exit(int fd)
{
    if (fd >= 0) {
        close(fd);
    }
}

/** @description: returns msec
 *  @param[in] : int - fd file descriptor
 *  @return: unsigned long
 */
unsigned long H264FrameReader::amba_hwtimer_msec(int fd)
{
    char pts[32];
    if (read(fd, pts, sizeof(pts)) < 0) {
        lseek(fd, 0L, SEEK_SET);
        perror("read");
        return 0;
    } else {
        lseek(fd, 0L, SEEK_SET);
        //the time unit of ambarella_hwtimer is 1/90000 sec.
        return (unsigned long)((strtoull((const char*)pts, (char **)NULL, 10))/90);
    }
}
