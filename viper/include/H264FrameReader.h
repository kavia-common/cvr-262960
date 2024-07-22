/**
##########################################################################
# If not stated otherwise in this file or this component's LICENSE
# file the following copyright and licenses apply:
#
# Copyright 2019 RDK Management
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
#include "ICvrClipStatusCallback.h"
#include "ICvrFrameAvailableCallback.h"

#include "IFrameProcessor.h"
#include <queue>
#include <mutex>
#include <condition_variable>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <signal.h>
#include "xStreamerConsumer.h"

constexpr const char* HW_TIMER = "/proc/ambarella/ambarella_hwtimer";
constexpr char FRAME_DUMP_PATH[] = "/tmp";
constexpr uint32_t RDKC_CVR_FILE_PATH_LEN = 0x01;
constexpr uint32_t RDKC_STREAM_FLAG_VIDEO = 0x01;
constexpr uint32_t RDKC_STREAM_FLAG_AUDIO = 0x02;
constexpr uint32_t RDKC_STREAM_FLAG_PADDING = 0x04;
constexpr uint32_t RDKC_STREAM_FLAG_ABSTIMESTAMP = 0x08;
constexpr uint32_t VIDEO_MASK = 0x0F;
constexpr uint32_t AUDIO_DURATION = 60;
constexpr uint32_t DEFAULT_FRAME_RATE = 10;
constexpr uint32_t DEFAULT_TIME_SCALE = 90000;
constexpr uint32_t DEFAULT_AUDIO_SAMPLE_RATE = 8000;
constexpr uint32_t DEFAULT_AUDIO_BIT_RATE = 12000;
constexpr uint32_t DEFAULT_SEGMENT_LENGTH = 16;
constexpr uint32_t DEF_CVR_CHANNEL = 1;
constexpr uint32_t STREAM_TYPE_AAC = 10;


class H264FrameReader : public IFrameReader {
public:
    H264FrameReader(const _InitConfig initConfig);

    //IFrameReader api's
    apiStatus StartReading();
    apiStatus initReader(const frameConfig& readerConfig);
    void StopReading();
    void ResumeReading();
    void closeReader();
    EncodedFrame getFrame();
    void toggleAudio(audioStatus val);
    void SetFrameAvailabeCallback(ICvrFrameAvailableCallback* frameAvailabecallback);
    void setClipStatusCallback(ICvrClipStatusCallback* statusCallback);

private:
    void ProcessFrame(const EncodedFrame& encodedFrame);
    void initAudioStream();
    void closeAudioStream();
    void closeConsumer();
    void pushFrameInQueue(frameInfoH264* consumerFrameInfo,bool isEOF = false);
    int amba_hwtimer_init(void);
    void amba_hwtimer_exit(int fd);
    unsigned long amba_hwtimer_msec(int fd);
    unsigned int compareTimestamp(unsigned int new_ts, unsigned int old_ts);
    
    std::queue<EncodedFrame> m_encodedFrameQueue;
    std::mutex m_queueMutex;
    std::condition_variable m_frameAvailable;
    std::mutex m_frameReadMutex;
    std::condition_variable m_framereadCV;
    bool m_readframe;
    bool m_isRunning;
    ICvrClipStatusCallback* m_statusCallback;
    ICvrFrameAvailableCallback* m_frameAvailabeCallback;

    uint8_t m_initFlag;
    uint8_t m_avFlag;
    uint8_t m_closeReaderFlag;
    uint32_t m_streamid;
    static int ms_hwtimerFD;
    int32_t m_streamFD;
    uint32_t m_firstFrameTS;
    uint8_t m_streamError;
    const _InitConfig m_initConfig;
    uint32_t m_segmentLength;
    audioStatus m_audioStatus;

    XStreamerConsumer m_objConsumer;
    frameInfoH264 *m_videoFrame;
    frameInfoH264 *m_videoKeyFrame;
    uint32_t m_frameNumber;
    uint32_t m_videoframeNumber;
    uint32_t m_audioframeNumber;
    stream_hal_stream_config m_videoConfig;
    
    void generateClipName();
    std::string m_clipName;
    std::string m_clipDumpPath;
    std::ofstream m_clipDumpFile;

};
