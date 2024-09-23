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

// Implementation of IFrameWriter
#include <fstream>
#include <sstream>
#include <cmath>

#include "FMP4FrameWriter.h"
#include "rdk_debug.h"
#include "telemetry_busmessage_sender.h"


FMP4FrameWriter::FMP4FrameWriter() : m_isWriterInitailized(false),
                                    m_width(0), m_height(0), m_fps(0),
                                    m_channels(0), m_sampleRate(0), m_clipSize(0),
                                    m_time_base(TIMEBASE), m_opts(nullptr),
                                    m_formatContext(nullptr), m_videoStream(nullptr),
                                    m_audioStream(nullptr), m_bsf(nullptr),
                                    m_bsfContext(nullptr), m_audioStatus(audioStatus::AUDIO_DISABLED),
                                    m_clipAvailabecallback(nullptr) {
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): FMP4FrameWriter constructor \n",__FUNCTION__,__LINE__);
}

FMP4FrameWriter::~FMP4FrameWriter() {
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): FMP4FrameWriter destructor \n", __FUNCTION__,__LINE__);
}

void FMP4FrameWriter::finalize() {
    // Write trailer
    if (av_write_trailer(m_formatContext) < 0) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error writing trailer \n", __FUNCTION__,__LINE__);
        t2_event_d("CVR_ERR_AvWriteTrailerFail", 1);
    }
    
    av_dict_free(&m_opts);
    if (m_formatContext != nullptr) {
        avio_close(m_formatContext->pb);
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): after avio_closep \n", __FUNCTION__,__LINE__);

        avformat_free_context(m_formatContext);
        m_formatContext = nullptr;
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): after avformat_free_context \n", __FUNCTION__,__LINE__);
    }

    if (m_bsfContext != nullptr) {
        av_bsf_free(&m_bsfContext);
        m_bsfContext = nullptr;
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): after av_bsf_free \n", __FUNCTION__,__LINE__);
    }
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): %s closed for writing\n", __FUNCTION__,__LINE__, m_filePath.c_str());
    m_clipAvailabecallback->onClipAvailable(m_filePath);
}

AVStream* FMP4FrameWriter::addStream(AVCodecID codecId, uint32_t timeBaseNum) {
    AVStream* stream = avformat_new_stream( m_formatContext, nullptr );
    if (!stream) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error creating stream \n", __FUNCTION__,__LINE__);
        t2_event_d("CVR_ERR_CvrRecstreamFail", 1);
        return nullptr;
    }

    stream->codecpar->codec_id = codecId;
    stream->id = m_formatContext->nb_streams - 1;
    // Set additional parameters for audio stream

    if (codecId == AV_CODEC_ID_AAC) {
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): setting audio codec parameters \n", __FUNCTION__,__LINE__);
        stream->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
        stream->codecpar->sample_rate = m_sampleRate;
        stream->codecpar->ch_layout.order = AV_CHANNEL_ORDER_UNSPEC;
        stream->codecpar->ch_layout.nb_channels = m_channels;
        stream->codecpar->format = AV_SAMPLE_FMT_S16;

        // Set the codec parameters for the bitstream filter context
        m_bsfContext->par_in->codec_id = codecId;
        m_bsfContext->par_in->codec_type = AVMEDIA_TYPE_AUDIO;
        m_bsfContext->par_in->sample_rate = m_sampleRate;
        m_bsfContext->par_in->ch_layout.order = AV_CHANNEL_ORDER_UNSPEC;
        m_bsfContext->par_in->ch_layout.nb_channels = m_channels;
        m_bsfContext->par_in->format = AV_SAMPLE_FMT_S16;

        // Initialize the bitstream filter context
        if (av_bsf_init(m_bsfContext) < 0) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Could not initialize aac_adtstoasc bitstream filter context \n",__FUNCTION__, __LINE__);
            t2_event_d("CVR_ERR_AvAACBSFInitFail", 1);
            av_bsf_free(&m_bsfContext);
            m_bsfContext = nullptr;
            return nullptr;
        }
    }
    else {
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): setting video codec parameters \n", __FUNCTION__,__LINE__);
        stream->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
        stream->codecpar->width = m_width;
        stream->codecpar->height = m_height;
        stream->codecpar->format = AV_PIX_FMT_YUV420P;
    }
    return stream;
}

void FMP4FrameWriter::toggleAudio(audioStatus val) {
    if ( m_audioStatus != val ) {
        m_audioStatus = val;
        RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): toggleAudio status is %d\n", __FUNCTION__, __LINE__,m_audioStatus);
    }
}

void FMP4FrameWriter:: initWriter(const frameConfig& frameConfig ) {
    m_audioStatus = frameConfig._audioStatus;
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): frame write audio status is: %d\n", __FUNCTION__,__LINE__,m_audioStatus);
    t2_event_s("Audiostatus_split", "frame write audio status is:");
}

FrameWriterError FMP4FrameWriter::writeFrame(AVPacket* packet) {
    FrameWriterError ret = FrameWriterError::None;
    // Dump packet details
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  Packet details:\n", __FUNCTION__,__LINE__);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  Stream Index: %d\n", __FUNCTION__,__LINE__, packet->stream_index);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  PTS: %lld\n", __FUNCTION__,__LINE__, packet->pts);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  DTS: %lld\n", __FUNCTION__,__LINE__, packet->dts);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  Duration: %lld\n", __FUNCTION__,__LINE__, packet->duration);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  Size: %d\n", __FUNCTION__,__LINE__,packet->size);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  Flags: %d\n", __FUNCTION__,__LINE__, packet->flags);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d):  Pos: %d\n", __FUNCTION__,__LINE__, packet->pos);
    int avret = av_interleaved_write_frame(m_formatContext, packet);
    if ( avret < 0 ) {
        char errorBuffer[AV_ERROR_MAX_STRING_SIZE];
        av_make_error_string(errorBuffer, sizeof(errorBuffer), avret);
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error writing frame %s \n", __FUNCTION__,__LINE__,errorBuffer);
        ret = FrameWriterError::InvalidFrame;
    } else {
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): Frame has been written \n", __FUNCTION__,__LINE__);
    }

    av_packet_unref(packet);
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): Frame has been written \n", __FUNCTION__,__LINE__);
    //av_packet_free(&packet);
    return ret;
}

FrameWriterError FMP4FrameWriter:: writeFrameToContainer( const EncodedFrame&& encodedFrame ) {
    FrameWriterError ret = FrameWriterError::None;
    if(false == m_isWriterInitailized) {
        // Format the path using the stream
        std::ostringstream osmfp4path;
        osmfp4path << FMP4_PATH << '/' << encodedFrame.clipName << ".mp4";
        m_filePath = osmfp4path.str();
        m_width = encodedFrame.frameWidth;
        m_height = encodedFrame.frameHeight;
        m_fps = encodedFrame.frameRate;
        if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
            m_channels = 1; // mono channel
            m_sampleRate = 8000; //8K
        }

        // Open output file
        if (avformat_alloc_output_context2(&m_formatContext, nullptr, "mp4", m_filePath.c_str()) < 0) {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error allocating output format context \n", __FUNCTION__,__LINE__);
            return FrameWriterError::AVOFCMemoryError;
        }

        // Set log level to AV_LOG_TRACE
        av_log_set_level(AV_LOG_ERROR);

        // Add H.264 video stream
        m_videoStream = addStream(AV_CODEC_ID_H264, m_fps);

        if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
            // Initialize the AAC bitstream filter
            m_bsf = av_bsf_get_by_name("aac_adtstoasc");
            if (!m_bsf) {
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Could not find aac_adtstoasc bitstream filter \n", __FUNCTION__,__LINE__);
                return FrameWriterError::AVAudioFilterNotFoundError;
            }

            // Initialize the bitstream filter context
            if (av_bsf_alloc(m_bsf, &m_bsfContext) < 0) {
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Could not allocate aac_adtstoasc bitstream filter context \n", __FUNCTION__,__LINE__);
                return FrameWriterError::AVAudioFilterAllocationError;
            }

            // Add AAC audio stream
            m_audioStream = addStream(AV_CODEC_ID_AAC, m_sampleRate);
        }

        // Open output file for writing
        if (avio_open(&m_formatContext->pb, m_filePath.c_str(), AVIO_FLAG_WRITE) < 0) {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error opening output file \n", __FUNCTION__,__LINE__);
            t2_event_d("CVR_ERR_AVIOOpenFail", 1);
            return FrameWriterError::AVFileOpenError;
        }
        else {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): kvs clip to server : %s \n", __FUNCTION__, __LINE__, encodedFrame.clipName.c_str());
            t2_event_s("KVS_INFO_ClipGen", "kvs clip to server :");
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): %s opened for writing\n", __FUNCTION__,__LINE__, m_filePath.c_str());
        }

        // set custom PRTF metadata on the video stream
        av_dict_set(&m_opts, "write_prft", "+wallclock", 0);

        //disable edit box for fixing ios native playback
        av_dict_set(&m_opts, "use_editlist", "0", 0);

        // set movie flags
        av_dict_set(&m_opts, "movflags", "+frag_keyframe+default_base_moof+delay_moov", 0);

        // Write headers
        if (avformat_write_header(m_formatContext, &m_opts) < 0) {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Error writing header \n", __FUNCTION__,__LINE__);
            t2_event_d("CVR_ERR_WriteHeaderFail", 1);
            return FrameWriterError::AVHeaderWriteError;
        }
        m_isWriterInitailized = true;
    }

    //check end of fragment frame
    if(VideoAudioframeType::VIDEO_EOF == encodedFrame.frameType ) {
        RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): finalize stream \n", __FUNCTION__,__LINE__);
        finalize();
        m_isWriterInitailized = false;
        RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): %s kvs clip size:%d\n", __FUNCTION__, __LINE__, encodedFrame.clipName.c_str(), m_clipSize);
        t2_event_s("KVSClipSize_split", "kvs clip size:");
        m_clipSize = 0;
        return FrameWriterError::None;
    }
    
    m_clipSize += encodedFrame.frame->frameSize;
    // Implementation for writing frame to fMP4 container
    if ( encodedFrame.frameType == VideoAudioframeType::AUDIO_FRAME ) {
        // Write audio frame
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): Audio packet write\n", __FUNCTION__, __LINE__);
        AVPacket audioPacket;
        av_init_packet(&audioPacket);
        audioPacket.stream_index = 1;
        audioPacket.data = const_cast<uint8_t*>(encodedFrame.frame->frameData);
        audioPacket.size = encodedFrame.frame->frameSize;
        audioPacket.pts = encodedFrame.frameArmPTS;
        audioPacket.dts = audioPacket.pts;
        av_packet_rescale_ts(&audioPacket, (AVRational){1, m_time_base}, (AVRational){1, m_sampleRate});

        // Apply the bitstream filter to each packet
        if (av_bsf_send_packet(m_bsfContext, &audioPacket) < 0) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Failed to send packet to aac_adtstoasc bitstream filter\n", __FUNCTION__, __LINE__);
            return FrameWriterError::AVAudioFilterSendError; 
        }

        // The packet has been filtered and can be written to the output file
        while (av_bsf_receive_packet(m_bsfContext, &audioPacket) == 0) {
            ret = writeFrame(&audioPacket);
            if ( ret != FrameWriterError::None ) {
                return ret;
            }
        }
    }
    else {
        // Write video frame
        RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR", "%s(%d): Video packet write\n", __FUNCTION__, __LINE__);
        AVPacket videoPacket;
        av_init_packet(&videoPacket);
        videoPacket.stream_index = 0;
        videoPacket.data = const_cast<uint8_t*>(encodedFrame.frame.get()->frameData);
        videoPacket.size = encodedFrame.frame.get()->frameSize;

        //if( VideoAudioframeType::VIDEO_IDR_FRAME ==  encodedFrame.frameType || VideoAudioframeType::VIDEO_I_FRAME ==  encodedFrame.frameType ) {
        if(  0 == encodedFrame.videoframeNumber ) {
            videoPacket.flags |= AV_PKT_FLAG_KEY;
        }

        //videoPacket.pts = i * videoStream->time_base.den / videoStream->time_base.num;
        //videoPacket.pts = std::floor(encodedFrame.videoframeNumber * m_time_base / 10);
        videoPacket.pts = encodedFrame.frameArmPTS;        
        videoPacket.dts = videoPacket.pts;
        ret = writeFrame(&videoPacket);
        if ( ret != FrameWriterError::None ) {
            return ret;
        }
    }
    return ret;
}

void FMP4FrameWriter::SetClipAvailabeCallback(ICvrClipAvailableCallback* clipAvailabecallback) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): SetClipAvailabeCallback call\n", __FUNCTION__, __LINE__);
    m_clipAvailabecallback = clipAvailabecallback;
}
