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

#include "KVSFrameProcessor.h"

LOGGER_TAG("com.amazonaws.kinesis.video.frameupload");

#define DEFAULT_REGION_ENV_VAR "AWS_DEFAULT_REGION"
#define KVS_LOG_CONFIG_ENV_VER "KVS_LOG_CONFIG"
#define KVSINITMAXRETRY 5

//Kinesis Video Stream definitions
#define DEFAULT_FRAME_DATA_SIZE_BYTE (1024*1024)
#define DEFAULT_RETENTION_PERIOD_HOURS 2
#define DEFAULT_KMS_KEY_ID ""
#define DEFAULT_MAX_LATENCY_SECONDS 30
#ifdef XCAM2
#define DEFAULT_FRAGMENT_DURATION_MILLISECONDS 15500
int time_difference = 16000;
#else
#define DEFAULT_FRAGMENT_DURATION_MILLISECONDS 14500
int time_difference = 15000;
#endif
#define DEFAULT_TIMECODE_SCALE_MILLISECONDS 1
#define DEFAULT_KEY_FRAME_FRAGMENTATION TRUE
#define DEFAULT_FRAME_TIMECODES TRUE
#define DEFAULT_FRAGMENT_ACKS TRUE
#define DEFAULT_RESTART_ON_ERROR TRUE
#define DEFAULT_RECALCULATE_METRICS TRUE
#define DEFAULT_STREAM_FRAMERATE 10
#define DEFAULT_AVG_BANDWIDTH_BPS (4 * 1024 * 1024)
#define DEFAULT_BUFFER_DURATION_SECONDS 60
#define DEFAULT_REPLAY_DURATION_SECONDS 40
#define DEFAULT_CONNECTION_STALENESS_SECONDS 20
#define DEFAULT_CODEC_ID "V_MPEG4/ISO/AVC"
#define DEFAULT_TRACKNAME "kinesis_video"
#define STORAGE_SIZE (6 * 1024 * 1024)
#define DEFAULT_ROTATION_TIME_SECONDS 2400
#define DEFAULT_VIDEO_TRACKID 1
#define DEFAULT_AUDIO_TRACK_NAME "audio"
#define DEFAULT_AUDIO_CODEC_ID "A_AAC"
#define DEFAULT_AUDIO_TRACKID 2
#define DEFAULT_CODECID_AACAUDIO "1588"
#define DEFAULT_CACHE_TIME_IN_SECONDS 86400 //24*3600 ~ 1 day
#define CVR_THRESHHOLD_COUNT_IN_MILLISECONDS  60000 //15sec*4 ~ 60 sec
#define AAC_HEADER_LENGTH 7
#define CVR_THRESHHOLD_FRAMEDROP_AUDIOVIDEO 1000
#define CVR_THRESHHOLD_FRAMEDROP_VIDEO 600
#define CVR_STATUS_FILE "/tmp/.cvr_status"
#define CVR_THRESHHOLD_COUNT  4
#define NANO_MILLI_FACTOR 1000000

// kvs stream callback apis
class SampleClientCallbackProvider : public ClientCallbackProvider {
  public:
    UINT64 getCallbackCustomData() override {
      return reinterpret_cast<UINT64> (this);
    }

    ClientReadyFunc getClientReadyCallback() override {
      return clientReadyHandler;
    }

    StorageOverflowPressureFunc getStorageOverflowPressureCallback() override {
      return storageOverflowPressure;
    }

   private:
    static STATUS clientReadyHandler(UINT64 custom_data, CLIENT_HANDLE client_handle);
    static STATUS storageOverflowPressure(UINT64 custom_handle, UINT64 remaining_bytes);
};

class SampleStreamCallbackProvider : public StreamCallbackProvider {
    UINT64 custom_data_;

  public:
    SampleStreamCallbackProvider(UINT64 custom_data) : custom_data_(custom_data) {}
    
    UINT64 getCallbackCustomData() override {
        return custom_data_;
    }

    StreamUnderflowReportFunc getStreamUnderflowReportCallback() {
        return streamUnderflowReportHandler;
    };

    StreamLatencyPressureFunc getStreamLatencyPressureCallback() {
        return streamLatencyPressureHandler;
    };

    DroppedFrameReportFunc getDroppedFrameReportCallback() {
        return droppedFrameReportHandler;
    };

    StreamConnectionStaleFunc getStreamConnectionStaleCallback() {
        return streamConnectionStaleHandler;
    };

    DroppedFragmentReportFunc getDroppedFragmentReportCallback() {
        return droppedFragmentReportHandler;
    };

    StreamErrorReportFunc getStreamErrorReportCallback() {
        return streamErrorReportHandler;
    };

    StreamReadyFunc getStreamReadyCallback() {
        return streamReadyHandler;
    };

    StreamClosedFunc getStreamClosedCallback() {
        return streamClosedHandler;
    };

    StreamDataAvailableFunc getStreamDataAvailableCallback() {
        return streamDataAvailableHandler;
    };

    FragmentAckReceivedFunc getFragmentAckReceivedCallback() {
        return FragmentAckReceivedHandler;
    };

    BufferDurationOverflowPressureFunc getBufferDurationOverflowPressureCallback() {
        return bufferDurationOverflowPressureHandler;
    };

   private:
    static STATUS streamUnderflowReportHandler(UINT64 custom_data, STREAM_HANDLE stream_handle);
    static STATUS streamLatencyPressureHandler(UINT64 custom_data, STREAM_HANDLE stream_handle,UINT64 buffer_duration);
    static STATUS droppedFrameReportHandler(UINT64 custom_data, STREAM_HANDLE stream_handle, UINT64 dropped_frame_timecode);
    static STATUS streamConnectionStaleHandler(UINT64 custom_data, STREAM_HANDLE stream_handle, UINT64 last_ack_duration);
    static STATUS droppedFragmentReportHandler(UINT64 custom_data,STREAM_HANDLE stream_handle,UINT64 timecode);
    static STATUS streamErrorReportHandler(UINT64 custom_data, STREAM_HANDLE stream_handle, UPLOAD_HANDLE upload_handle, 
                                        UINT64 errored_timecode, STATUS status_code);
    static STATUS streamReadyHandler(UINT64 custom_data, STREAM_HANDLE stream_handle);
    static STATUS streamClosedHandler(UINT64 custom_data, STREAM_HANDLE stream_handle,UPLOAD_HANDLE stream_upload_handle);
    static STATUS streamDataAvailableHandler(UINT64 custom_data, STREAM_HANDLE stream_handle, PCHAR stream_name, 
                                           UPLOAD_HANDLE stream_upload_handle, UINT64 duration_available,UINT64 size_available);
    static STATUS FragmentAckReceivedHandler(UINT64 custom_data,STREAM_HANDLE stream_handle,UPLOAD_HANDLE upload_handle,PFragmentAck pFragmentAck);
    static STATUS bufferDurationOverflowPressureHandler(UINT64 custom_data, STREAM_HANDLE stream_handle, UINT64 remaining_duration);
};

class SampleCredentialProvider : public StaticCredentialProvider {
  // Test rotation period is 40 second for the grace period.
  const std::chrono::duration<uint64_t> ROTATION_PERIOD = std::chrono::seconds(DEFAULT_ROTATION_TIME_SECONDS);
 public:
  SampleCredentialProvider(const Credentials &credentials) :
      StaticCredentialProvider(credentials) {}

  void updateCredentials(Credentials &credentials) override {
    // Copy the stored creds forward
    credentials = credentials_;

    // Update only the expiration
    auto now_time = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch());
    auto expiration_seconds = now_time + ROTATION_PERIOD;
    credentials.setExpiration(std::chrono::seconds(expiration_seconds.count()));
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): New credentials expiration is %u\n", __FUNCTION__, __LINE__, credentials.getExpiration().count());
  }
};

class SampleDeviceInfoProvider : public DefaultDeviceInfoProvider {
 public:
  SampleDeviceInfoProvider() {}

  device_info_t getDeviceInfo() override {
    auto device_info = DefaultDeviceInfoProvider::getDeviceInfo();
    device_info.storageInfo.storageSize = STORAGE_SIZE;
    device_info.clientInfo.stopStreamTimeout = 30 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    device_info.clientInfo.createClientTimeout = 30 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    device_info.clientInfo.createStreamTimeout = 30 * HUNDREDS_OF_NANOS_IN_A_SECOND;
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): SampleDeviceInfoProvider : storage size : %llu \n", __FUNCTION__, __LINE__, device_info.storageInfo.storageSize);
    return device_info;
  }
};

/* client callbacks start*/
STATUS SampleClientCallbackProvider::clientReadyHandler(UINT64 custom_data, CLIENT_HANDLE client_handle) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): clientReadyHandler \n", __FUNCTION__, __LINE__);
    return STATUS_SUCCESS;
}

STATUS SampleClientCallbackProvider::storageOverflowPressure(UINT64 custom_handle, UINT64 remaining_bytes) {
	UNUSED_PARAM(custom_handle);
	static int reportingStorageBytesCount=0;
	if( (reportingStorageBytesCount % 10) == 0 ) {
		LOG_ERROR("Reporting storage overflow. Bytes remaining" << remaining_bytes);
	}
	reportingStorageBytesCount++;
	return STATUS_SUCCESS;
}
/* client callbacks end*/


/* stream callbacks start*/
STATUS SampleStreamCallbackProvider::streamUnderflowReportHandler(UINT64 custom_data, STREAM_HANDLE stream_handle) {
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::streamUnderflowReportHandler - Enter\n", __FUNCTION__, __LINE__);
	static int underFlowCount=0;
	if( (underFlowCount % 10) == 0 ) {
		RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): SampleStreamCallbackProvider::streamUnderflowReportHandler\n", __FUNCTION__, __LINE__);
                underFlowCount=0;
	}
	underFlowCount++;
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::streamUnderflowReportHandler - Exit\n", __FUNCTION__, __LINE__);
        return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::streamLatencyPressureHandler(UINT64 custom_data,
                                                             STREAM_HANDLE stream_handle,
                                                             UINT64 buffer_duration) {
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::streamLatencyPressureHandler - Enter\n", __FUNCTION__, __LINE__);
	static int latencyPressureCount=0;
	if( (latencyPressureCount % 10) == 0 ) {
		LOG_ERROR("SampleStreamCallbackProvider::streamLatencyPressureHandler : buffer_duration - " << buffer_duration);
                latencyPressureCount=0;
	}
	latencyPressureCount++;
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::streamLatencyPressureHandler - Exit\n", __FUNCTION__, __LINE__);
        return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::droppedFrameReportHandler(UINT64 custom_data, STREAM_HANDLE stream_handle,
                                                        UINT64 dropped_frame_timecode) {
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::droppedFrameReportHandler - Enter\n", __FUNCTION__, __LINE__);
	static int droppedFrameReportHandlerCount=0;
	CustomData *customDataObj = reinterpret_cast<CustomData *>(custom_data);
	if( customDataObj->kinesis_video_stream != NULL)
	{
		if( (droppedFrameReportHandlerCount % 10) == 0 )
		{
			LOG_ERROR("SampleStreamCallbackProvider::droppedFrameReportHandler : dropped_frame_timecode : " << dropped_frame_timecode);
                        droppedFrameReportHandlerCount=0;
		}
		droppedFrameReportHandlerCount++;
	}
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::droppedFrameReportHandler - Exit \n", __FUNCTION__, __LINE__);
	return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::streamConnectionStaleHandler(UINT64 custom_data,
                                                             STREAM_HANDLE stream_handle,
                                                             UINT64 last_ack_duration) {
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::streamConnectionStaleHandler - Enter \n", __FUNCTION__, __LINE__);
	static int connectionStaleCount =0;
	if( (connectionStaleCount % 10) == 0 ) {
		LOG_ERROR("SampleStreamCallbackProvider::streamConnectionStaleHandler : last_ack_duration : " << last_ack_duration);
                connectionStaleCount=0;
	}
	connectionStaleCount++;
	RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): SampleStreamCallbackProvider::streamConnectionStaleHandler - Exit \n", __FUNCTION__, __LINE__);
    return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::droppedFragmentReportHandler(UINT64 custom_data,
                                                             STREAM_HANDLE stream_handle,
                                                             UINT64 timecode) {
    static int droppedFrameCount=0;
    if( (droppedFrameCount % 10) == 0 ) {
        LOG_ERROR("SampleStreamCallbackProvider::droppedFragmentReportHandler : fragment_timecode : " << timecode);
        droppedFrameCount=0;
    }
    droppedFrameCount++;
    return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::streamErrorReportHandler(UINT64 custom_data, STREAM_HANDLE stream_handle,
                                                       UPLOAD_HANDLE upload_handle, UINT64 errored_timecode, 
                                                       STATUS status_code) {
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): SampleStreamCallbackProvider::streamErrorReportHandler - Enter \n", __FUNCTION__, __LINE__ );
    std::stringstream status_strstrm;
    status_strstrm << "0x" << std::hex << status_code;
    CustomData *customDataObj = reinterpret_cast<CustomData *>(custom_data);

    if (customDataObj->kinesis_video_stream != NULL) {
        LOG_ERROR("streamErrorReportHandler Error code : " <<  status_strstrm.str());
        customDataObj->isstreamerror_reported = true;
    }
    //callbackObj->onUploadError(customDataObj->clip_name, status_strstrm.str().c_str());
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): SampleStreamCallbackProvider::streamErrorReportHandler - Exit \n", __FUNCTION__, __LINE__ );
    return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::streamReadyHandler(UINT64 custom_data, STREAM_HANDLE stream_handle) {
    CustomData *customDataObj = reinterpret_cast<CustomData *>(custom_data);
    if ( false == customDataObj->stream_created ) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d):SampleStreamCallbackProvider::streamReadyHandler invoked \n", __FUNCTION__, __LINE__);
        customDataObj->stream_created = true;
    }
    return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::streamClosedHandler(UINT64 custom_data,
                                                    STREAM_HANDLE stream_handle,
                                                    UPLOAD_HANDLE stream_upload_handle) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): SampleStreamCallbackProvider::streamClosedHandler invoked\n", __FUNCTION__, __LINE__);
    return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::streamDataAvailableHandler(UINT64 custom_data,
                                                           STREAM_HANDLE stream_handle,
                                                           PCHAR stream_name,
                                                           UPLOAD_HANDLE stream_upload_handle,
                                                           UINT64 duration_available,
                                                           UINT64 size_available) {
    RDK_LOG( RDK_LOG_TRACE1,"LOG.RDK.CVR","%s(%d): SampleStreamCallbackProvider::streamDataAvailableHandler invoked\n",__FUNCTION__, __LINE__);
    return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::FragmentAckReceivedHandler(UINT64 custom_data,STREAM_HANDLE stream_handle,
                                                         UPLOAD_HANDLE upload_handle,PFragmentAck pFragmentAck) {
    RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): SampleStreamCallbackProvider::FragmentAckReceivedHandler - Enter \n", __FUNCTION__, __LINE__ );
	CustomData *customDataObj = reinterpret_cast<CustomData *>(custom_data);
	static uint64_t totalclipcount = 0;
	static uint64_t totalclipuploadtime = 0;
    std::chrono::system_clock::time_point time_now;

	RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Reporting fragment ACK received. Fragment timecode %llu\n", pFragmentAck->timestamp );
	RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Reporting fragment ACK received. Fragment type %d\n", pFragmentAck->ackType );
	RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Reporting fragment ACK received. Fragment seq number %s\n", pFragmentAck->sequenceNumber );

	if (pFragmentAck->ackType == FRAGMENT_ACK_TYPE_PERSISTED) {
        time_now = std::chrono::system_clock::now();
		customDataObj->lastclippersisted_time = time_now;

        //log current epoch time in file
        std::ofstream ofs(CVR_STATUS_FILE,std::ios::out | std::ios::binary);
        if (!ofs.is_open()) {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d):  Error in opening persisted update file\n",__FUNCTION__, __LINE__);
        } else {
            ofs << std::chrono::system_clock::to_time_t(time_now);
            ofs.close();
        }

        //Iterate to find the right clip
		std::map<uint64_t, std::string>::iterator it;
		it = customDataObj->clipmapwithtimecode.find(pFragmentAck->timestamp);
		if (it != customDataObj->clipmapwithtimecode.end()) {
            string persistedclip;
			persistedclip = it->second;

			//callbackObj->onUploadSuccess(persistedclip.c_str());
            // Invoke the callback
            RDK_LOG(RDK_LOG_TRACE1,"LOG.RDK.CVR","Before callback\n" );
            if (customDataObj->clipstatuscallback) {
                RDK_LOG(RDK_LOG_TRACE1,"LOG.RDK.CVR","Inside callback\n" );
                customDataObj->clipstatuscallback->onUploadResult(persistedclip,uploadStatus::UPLOAD_SUCCESS );
            }
            RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Reporting fragment ACK received. Fragment seq number %s\n", pFragmentAck->sequenceNumber );


			for ( auto& x: customDataObj->clipmapwithtimecode) 
				RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Before Erase persist ack Pending clips: clipName - %s timecode - %llu\n", x.second.c_str(), x.first);
			
            //remove the item found above, as it is already notified.
			//delete the entries lesser than this index.
            customDataObj->clipmapwithtimecode.erase(customDataObj->clipmapwithtimecode.begin(), it);
            customDataObj->clipmapwithtimecode.erase(it);
			
            for ( auto& x: customDataObj->clipmapwithtimecode) 
				RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","after Erase persist ack Pending clips: clipName - %s timecode - %llu\n", x.second.c_str(), x.first);

            //Iterate to find the right clip
	        std::map<std::string,std::chrono::system_clock::time_point>::iterator it2;
			it2 = customDataObj->clipmapwithrealtime.find(persistedclip);
			if (it2 != customDataObj->clipmapwithrealtime.end()) {
			    std::chrono::system_clock::time_point firstframesenttime = it2->second;
                time_now = std::chrono::system_clock::now();
                std::chrono::milliseconds time_diff = std::chrono::duration_cast<std::chrono::milliseconds>(time_now - firstframesenttime);
                totalclipuploadtime+=time_diff.count();
                totalclipcount++;
                uint64_t avgtime_clipupload = totalclipuploadtime/totalclipcount ;

			    //epochtime_senttokvssdk, currenttime, epochfragmenttimecode_server, fragmentnumber, timediff
			    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): kvsclip upload successful %s, %lld, %s, %lld \n",
                               __FUNCTION__, __LINE__, persistedclip.c_str(), pFragmentAck->timestamp, pFragmentAck->sequenceNumber, time_diff.count());
                t2_event_d("KVS_INFO_ClipUpload", 1);
			    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): kvs upload persisted time and clip sent time:%llu,%llu\n",
                               __FUNCTION__, __LINE__,std::chrono::duration_cast<std::chrono::milliseconds>(time_now.time_since_epoch()).count(), std::chrono::duration_cast<std::chrono::milliseconds>(firstframesenttime.time_since_epoch()).count());
			    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): kvs upload stats:%lld,%lld,%lld\n",
                               __FUNCTION__, __LINE__,time_diff.count(),avgtime_clipupload,totalclipcount);
                t2_event_s("KVSClip_split", "kvs upload stats:");

                //erase found time from map
                for ( auto& x: customDataObj->clipmapwithrealtime)
	                RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Before Erase  time : clipName - %s realtime - %llu\n", x.first.c_str(), std::chrono::duration_cast<std::chrono::milliseconds>(x.second.time_since_epoch()).count());
			    
                customDataObj->clipmapwithrealtime.erase(customDataObj->clipmapwithrealtime.begin(), it2);
                customDataObj->clipmapwithrealtime.erase(it2);

                for ( auto& x: customDataObj->clipmapwithrealtime)
                    RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","After Erase time : clipName - %s realtime - %llu\n", x.first.c_str(), std::chrono::duration_cast<std::chrono::milliseconds>(x.second.time_since_epoch()).count());
		    }
        }
    }

	if (pFragmentAck->ackType == FRAGMENT_ACK_TYPE_ERROR) {
        RDK_LOG(RDK_LOG_ERROR,"LOG.RDK.CVR","Reporting fragment ACK received. Fragment timecode %llu\n", pFragmentAck->timestamp );
        RDK_LOG(RDK_LOG_ERROR,"LOG.RDK.CVR","Reporting fragment ACK received. Fragment type %d\n", pFragmentAck->ackType );
        RDK_LOG(RDK_LOG_ERROR,"LOG.RDK.CVR","Reporting fragment ACK received. Fragment seq number %s\n", pFragmentAck->sequenceNumber );

		std::string clipName;
		std::map<uint64_t, std::string>::iterator it;
		it = customDataObj->clipmapwithtimecode.find(pFragmentAck->timestamp);
		if (it != customDataObj->clipmapwithtimecode.end()) {
			clipName = it->second;
			for ( auto& x: customDataObj->clipmapwithtimecode) 
				RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Before Erase Error ack Pending clips: clipName - %s timecode - %llu\n", x.second.c_str(), x.first);

			customDataObj->clipmapwithtimecode.erase (it);
			for ( auto& x: customDataObj->clipmapwithtimecode) 
				RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","After Erase Error ack Pending clips: clipName - %s timecode - %llu\n", x.second.c_str(), x.first);

			//callbackObj->onUploadError(clipName.c_str(),"failed");
            // Invoke the callback
            if (customDataObj->clipstatuscallback) {
                customDataObj->clipstatuscallback->onUploadResult(clipName,uploadStatus::UPLOAD_FAILURE );
            }
			RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): kvsclip upload unsuccessful %s\n",__FUNCTION__, __LINE__,clipName.c_str());
            t2_event_d("KVS_ERR_ClipUploadFail", 1);


            //Iterate to find the right clip
	        std::map<std::string,std::chrono::system_clock::time_point>::iterator it2;
			it2 = customDataObj->clipmapwithrealtime.find(clipName);
			if (it2 != customDataObj->clipmapwithrealtime.end()) {
			    std::chrono::system_clock::time_point firstframesenttime = it2->second;
                for ( auto& x: customDataObj->clipmapwithrealtime)
                    RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","Before Erase Error ack time : clipName - %s realtime - %llu\n", x.first.c_str(), std::chrono::duration_cast<std::chrono::milliseconds>(x.second.time_since_epoch()).count());
                
                customDataObj->clipmapwithrealtime.erase(it2);

                for ( auto& x: customDataObj->clipmapwithrealtime)
                    RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","After Erase Error ack time : clipName - %s realtime - %llu\n", x.first.c_str(), std::chrono::duration_cast<std::chrono::milliseconds>(x.second.time_since_epoch()).count());
            }
		}
	}
	RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d):SampleStreamCallbackProvider::FragmentAckReceivedHandler - Exit\n", __FUNCTION__, __LINE__);
	return STATUS_SUCCESS;
}

STATUS SampleStreamCallbackProvider::bufferDurationOverflowPressureHandler(UINT64 custom_data,
                                                                      STREAM_HANDLE stream_handle,
                                                                      UINT64 remaining_duration) {
    static int bufferdurationOverflowCount=0;
    if( (bufferdurationOverflowCount % 10) == 0 ) {
        LOG_ERROR("SampleStreamCallbackProvider::bufferDurationOverflowPressureHandler invoked : remaining_duration : " <<  remaining_duration);
        bufferdurationOverflowCount=0;
    }
    bufferdurationOverflowCount++;
    return STATUS_SUCCESS;
}

// kvs stream callback apis end

//Api to set kvs tags
void KVSFrameProcessor:: setKVSTags(std::map<string, string> &tagsmap) {
    char fw_name[FW_NAME_MAX_LENGTH] = {0};
    char device_mac[CAM_MAC_MAX_LENGTH] = {0};
    char version_num[VER_NUM_MAX_LENGTH] = {0};
    char tag_name[MAX_TAG_NAME_LEN] = {0};
    char tag_val[MAX_TAG_VALUE_LEN] = {0};

    //Retrieve the Firmware version
    if (getCameraFirmwareVersion(fw_name) != 0) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVRUPLOAD","%s(%d): ERROR in reading camera firmware version\n", __FUNCTION__, __LINE__);
    }
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVRUPLOAD","%s(%d): The firmware image is %s\n", __FUNCTION__, __LINE__, fw_name);

    //update tag with firmware name
    sprintf(tag_name, "RDKC_FIRMWARE");
    sprintf(tag_val, "%s", fw_name);
    tagsmap.emplace(std::make_pair(tag_name, tag_val));

    //Retrieve the Device MAC
    if (getDeviceMacValue(device_mac) != 0) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVRUPLOAD","%s(%d): ERROR in reading camera MAC\n", __FUNCTION__, __LINE__);
    }
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVRUPLOAD","%s(%d): The device MAC is %s\n", __FUNCTION__, __LINE__, device_mac);

    //update tag with mac address
    memset(tag_name, 0, MAX_TAG_NAME_LEN);
    memset(tag_val, 0, MAX_TAG_NAME_LEN);
    sprintf(tag_name, "RDKC_MAC");
    sprintf(tag_val, "%s", device_mac);
    tagsmap.emplace(std::make_pair(tag_name, tag_val));

    //Retrieve the Version Number
    if (getCameraVersionNum(version_num) != 0) {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVRUPLOAD","%s(%d): ERROR in reading camera image version number\n", __FUNCTION__, __LINE__);
    }
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVRUPLOAD","%s(%d): The device image version number is %s\n", __FUNCTION__, __LINE__, version_num);

    //update tag with mac address
    memset(tag_name, 0, MAX_TAG_NAME_LEN);
    memset(tag_val, 0, MAX_TAG_NAME_LEN);
    sprintf(tag_name, "RDKC_VERSION");
    sprintf(tag_val, "%s", version_num);
    tagsmap.emplace(std::make_pair(tag_name, tag_val));
}

//kinesis producer init
void KVSFrameProcessor:: kinesisVideoInit() {
    unique_ptr<DeviceInfoProvider> device_info_provider = make_unique<SampleDeviceInfoProvider>();
    unique_ptr<ClientCallbackProvider> client_callback_provider = make_unique<SampleClientCallbackProvider>();
    unique_ptr<StreamCallbackProvider> stream_callback_provider = make_unique<SampleStreamCallbackProvider>(
            reinterpret_cast<UINT64>(&m_data));

    char const *defaultRegion;
    char const *iot_get_credential_endpoint;
    char const *cert_path;
    char const *private_key_path;
    char const *role_alias;
    char const *ca_cert_path;
    char const *streamname;
    string defaultRegionStr;
    
    unique_ptr<CredentialProvider> credential_provider;
    if (nullptr!=(iot_get_credential_endpoint = getenv("IOT_GET_CREDENTIAL_ENDPOINT")) &&
            nullptr!=(cert_path = getenv("CERT_PATH")) &&
            nullptr!=(private_key_path = getenv("PRIVATE_KEY_PATH")) &&
            nullptr!=(role_alias = getenv("ROLE_ALIAS")) &&
            nullptr!=(ca_cert_path = getenv("CA_CERT_PATH")) &&
            nullptr!=(streamname = getenv("STREAM_NAME"))) {
        LOG_INFO("Using IoT credentials for Kinesis Video Streams : "  << streamname << " iot_get_credential_endpoint : " << iot_get_credential_endpoint << " cert_path : " << cert_path
                << " private_key_path : " << private_key_path << " role_alias : " << role_alias << " ca_cert_path : " << ca_cert_path );
        
        credential_provider = make_unique<IotCertCredentialProvider>(iot_get_credential_endpoint,
                string(cert_path),
                string(private_key_path),
                string(role_alias),
                string(ca_cert_path),
                string(streamname)
                );
    }

    //stream name
    STRNCPY(m_data.stream_name, streamname,MAX_STREAM_NAME_LEN);
    m_data.stream_name[MAX_STREAM_NAME_LEN -1] = '\0';
    LOG_INFO("kinesisVideoInit enter data stream name " << m_data.stream_name);

    //region
    if (nullptr==(defaultRegion = getenv(DEFAULT_REGION_ENV_VAR))) {
        defaultRegionStr = DEFAULT_AWS_REGION;
    } else {
        defaultRegionStr = string(defaultRegion);
    }

    LOG_INFO("kinesisVideoInit defaultRegion = " << defaultRegionStr);

#if defined ( CVR_PLATFORM_RPI )
    //cache callback
    unique_ptr<DefaultCallbackProvider>
        cachingEndpointOnlyCallbackProvider = make_unique<CachingEndpointOnlyCallbackProvider>(
                move(client_callback_provider),
                move(stream_callback_provider),
                move(credential_provider),
                defaultRegionStr,
                "",
                "",
                "",
                "",
                DEFAULT_CACHE_TIME_IN_SECONDS);
#else
    //cache callback
    unique_ptr<DefaultCallbackProvider>
        cachingEndpointOnlyCallbackProvider = make_unique<CachingEndpointOnlyCallbackProvider>(
                move(client_callback_provider),
                move(stream_callback_provider),
                move(credential_provider),
                defaultRegionStr,
                "",
                "",
                "",
                "",
                std::chrono::seconds(DEFAULT_CACHE_TIME_IN_SECONDS));
#endif

    m_data.kinesis_video_producer = KinesisVideoProducer::createSync(move(device_info_provider),
            move(cachingEndpointOnlyCallbackProvider));

    LOG_INFO("Kinesis Video Streams Client is ready");
}

//kinesis stream init
void KVSFrameProcessor::kinesisVideoStreamInit() {
	string content_type;
    std::map<string, string> tags;

	if ( m_data.gkvsclip_audio ) {
		content_type = "video/h264,audio/aac";
	}
	else {
		content_type = "video/h264";
	}
	RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): content_type = %s\n", __FUNCTION__, __LINE__, content_type.c_str());

	setKVSTags(tags);
    for ( auto& x: tags) {
        RDK_LOG(RDK_LOG_DEBUG,"LOG.RDK.CVR","tag tagname - %s tagvalue - %s\n", x.first.c_str(),x.second.c_str());
    }

	auto stream_definition = make_unique<StreamDefinition>(m_data.stream_name,
			hours(DEFAULT_RETENTION_PERIOD_HOURS),
			&tags,
			DEFAULT_KMS_KEY_ID,
			STREAMING_TYPE_REALTIME, 
			content_type,
			duration_cast<milliseconds> (seconds(DEFAULT_MAX_LATENCY_SECONDS)),
			milliseconds(DEFAULT_FRAGMENT_DURATION_MILLISECONDS),
			milliseconds(DEFAULT_TIMECODE_SCALE_MILLISECONDS),
			DEFAULT_KEY_FRAME_FRAGMENTATION,
			DEFAULT_FRAME_TIMECODES,
			true,
			DEFAULT_FRAGMENT_ACKS,
			DEFAULT_RESTART_ON_ERROR,
			DEFAULT_RECALCULATE_METRICS,
			NAL_ADAPTATION_ANNEXB_CPD_NALS | NAL_ADAPTATION_ANNEXB_NALS, 
			DEFAULT_STREAM_FRAMERATE,
			DEFAULT_AVG_BANDWIDTH_BPS,
			seconds(DEFAULT_BUFFER_DURATION_SECONDS),
			seconds(DEFAULT_REPLAY_DURATION_SECONDS),
			seconds(DEFAULT_CONNECTION_STALENESS_SECONDS),
			DEFAULT_CODEC_ID,
			DEFAULT_TRACKNAME,
			nullptr,
			0,
			MKV_TRACK_INFO_TYPE_VIDEO,
			vector<uint8_t>(),
			DEFAULT_VIDEO_TRACKID);

	if ( m_data.gkvsclip_audio ) {
		LOG_INFO("Kinesis video stream init audio video case");
        m_data.stream_created = false;
		stream_definition->addTrack(DEFAULT_AUDIO_TRACKID, DEFAULT_AUDIO_TRACK_NAME, DEFAULT_AUDIO_CODEC_ID, MKV_TRACK_INFO_TYPE_AUDIO);
		m_data.kinesis_video_stream = m_data.kinesis_video_producer->createStreamSync(move(stream_definition));
	} else {
		LOG_INFO("Kinesis video stream init video case");
        m_data.stream_created = false;
		m_data.kinesis_video_stream = m_data.kinesis_video_producer->createStreamSync(move(stream_definition));
	}

	RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): Stream %s is ready\n", __FUNCTION__, __LINE__, m_data.stream_name );
}

//kvs video stream uninit
void KVSFrameProcessor:: kinesisVideoStreamUninit() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d) : kvs stream uninit started\n", __FUNCTION__, __LINE__);
    if (m_data.kinesis_video_stream != NULL) {
        m_data.stream_started = false;
        m_data.stream_created = false;
        m_data.kinesis_video_stream->stop();
        m_data.kinesis_video_producer->freeStream(m_data.kinesis_video_stream);
        m_data.kinesis_video_stream = NULL;
    }
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d) : kvs stream uninit done\n", __FUNCTION__, __LINE__);
    t2_event_d("KVS_INFO_StrmUnInit", 1);
}

void KVSFrameProcessor:: kinesisVideoStreamUninitSync() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d) : kvs stream uninit started\n", __FUNCTION__, __LINE__);
    if (m_data.kinesis_video_stream != NULL) {
        m_data.stream_started = false;
        m_data.stream_created = false;
        m_data.kinesis_video_stream->stopSync();
        m_data.kinesis_video_producer->freeStream(m_data.kinesis_video_stream);
        m_data.kinesis_video_stream = NULL;
    }
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d) : kvs stream uninit done\n", __FUNCTION__, __LINE__);
    t2_event_d("KVS_INFO_StrmUnInit", 1);
}


//kvs video stream uninit
void KVSFrameProcessor:: kvsStreamUnInit() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d) : kvsStreamUnInit\n", __FUNCTION__, __LINE__);
    kinesisVideoStreamUninit();
    return;
}

//recreate stream
bool KVSFrameProcessor::recreate_stream() {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d) : Attempt to recreate kinesis video stream \n", __FUNCTION__, __LINE__);
    t2_event_d("KVS_ERR_RecreateClip", 1);
    kinesisVideoStreamUninit();
    //sleep required between free stream and recreate stream to avoid crash
    bool do_repeat = true;
    int retry=0;
    do {
        try {
		    kinesisVideoStreamInit();
		    do_repeat = false;
        } catch (runtime_error &err) {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d) : Failed to create kinesis video stream : retrying \n", __FUNCTION__, __LINE__);
                    t2_event_d("KVS_ERR_CreateStream", 1);
            this_thread::sleep_for(std::chrono::seconds(2));
            retry++;
            if ( retry > KVSINITMAXRETRY ) {
                RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d) : FATAL : Max retry reached in recreate_stream \n", __FUNCTION__, __LINE__);
                return false;
            }
        }
    } while(do_repeat);

    //update persisted time in case of recreate stream
    std::chrono::system_clock::time_point time_now = std::chrono::system_clock::now();
    m_data.lastclippersisted_time = time_now;
    return true;
}

//reset stream
bool KVSFrameProcessor::reset_stream() {
  RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVRUPLOAD","%s(%d) : Attempt to reset kinesis video stream \n", __FUNCTION__, __LINE__);
  t2_event_d("KVS_ERR_RecreateClip", 1);
  bool do_repeat = true;
  bool status =  false;
  int retry=0;
  do {
    status = m_data.kinesis_video_stream->resetStream();
    if (true == status) {
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVRUPLOAD","%s(%d) : Sucess in resetting the stream\n", __FUNCTION__, __LINE__);
        do_repeat = false;
        break;
    } else {
        RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d) : Failed to reset kinesis video stream : retrying \n", __FUNCTION__, __LINE__);
		this_thread::sleep_for(std::chrono::seconds(2));
        retry++;
        if ( retry > KVSINITMAXRETRY )
        {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d) : FATAL : Max retry reached in reset stream\n", __FUNCTION__, __LINE__);
            return false;
        }
    }
  } while(do_repeat);

  //update persisted time in case of reset stream
  std::chrono::system_clock::time_point time_now = std::chrono::system_clock::now();
  m_data.lastclippersisted_time = time_now;
  return true;
}


void KVSFrameProcessor::create_kinesis_video_frame(Frame *frame, const nanoseconds &pts, const nanoseconds &dts, FRAME_FLAGS flags,
                               uint8_t *framedata, size_t len,int track_Id, uint64_t &timestamp) {
    //skip AAC header since sdk expects raw data only
    static void* parsedframedata;

    if(track_Id == 1) {
        parsedframedata=framedata;
    } else {
        parsedframedata=&framedata[AAC_HEADER_LENGTH];
        len=len-AAC_HEADER_LENGTH;
    }

    frame->flags = flags;
	frame->decodingTs = static_cast<UINT64>(dts.count()) / DEFAULT_TIME_UNIT_IN_NANOS;
	frame->presentationTs = static_cast<UINT64>(pts.count()) / DEFAULT_TIME_UNIT_IN_NANOS;
    frame->duration = 0;
    frame->size = static_cast<UINT32>(len);
    frame->frameData = reinterpret_cast<PBYTE>(parsedframedata);
    frame->trackId = track_Id;

}

/** @description: Initialize kvs stream
 *  @param[in]: stream_id and recreateflag
 *  @return: bool - SUCCESS or FAILURE
 */
int KVSFrameProcessor::kvsInit() {
    RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): KVSFrameProcessor::kvsInit Enter\n", __FUNCTION__,__LINE__);
    //callbackObj = callback;

    // init kvs log config
    if (false == m_islogconfigdone) {
        char const *kvslogconfig = NULL;

        if (nullptr == (kvslogconfig = getenv(KVS_LOG_CONFIG_ENV_VER))) {
            kvslogconfig = "/etc/kvs_log_configuration";
        }

        PropertyConfigurator::doConfigure(kvslogconfig);

        LOG_DEBUG("kvsInit - kvs log config :" << kvslogconfig);

        m_islogconfigdone = true;
    }

    // init kinesis video
    try {
        kinesisVideoInit();
    } catch (runtime_error &err) {
        RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): kinesisVideoInit exited with error: %s\n", __FUNCTION__, __LINE__, err.what());
        return -1;
    }

    RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): KVSFrameProcessor::kvsInit Exit\n", __FUNCTION__,__LINE__);
    return 0;
}

//kvs_video_stream init
int KVSFrameProcessor::kvsStreamInit( unsigned short& contentchangestatus) {
    bool ret = false;

    //update custom data parameters
    m_data.gkvsclip_audio = m_kvsclip_audio;
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): audio=%d \n", __FUNCTION__, __LINE__, m_kvsclip_audio);

    //In normal case init then recreate
    if( 0 == contentchangestatus ) {
        //init kinesis stream
        try {
            kinesisVideoStreamInit();
            ret = true;
        } catch (runtime_error &err) {
            RDK_LOG( RDK_LOG_ERROR,"LOG.RDK.CVR","%s(%d): Time out error in kinesisVideoStreamInit \n", __FUNCTION__, __LINE__);
            ret = recreate_stream();
        }
    } else { 
        //in content change recreate stream
        ret = recreate_stream();
    }

    return ret;
}

/** @description: creates kvs stream
 *  @param[in]:  recreateflag
 *  @return: bool - SUCCESS or FAILURE
 */
bool KVSFrameProcessor::createkvsstream(unsigned short recreateflag) {
    int ret_kvs = RDKC_SUCCESS;

    // kvs init
    if (!m_iskvsInitDone) {
        do {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): Invoking kvsInit\n", __FUNCTION__, __LINE__);
            ret_kvs = kvsInit();

            static int retry = 0;
            if (0 != ret_kvs) {
                retry++;
                if (retry > KVSINITMAXRETRY) {
                    RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d) : FATAL : Max retry reached in kvsInit exit process %d\n", __FUNCTION__, __LINE__);
                    //cvr_close();
                    exit(0);
                    return false;
                }
                m_iskvsInitDone = false;
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d) : kvsInit Failed retry number : %d \n", __FUNCTION__, __LINE__, retry);
                sleep(2);
            }
            else if (0 == ret_kvs) {
                RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): kvsInit success \n", __FUNCTION__, __LINE__);
                m_iskvsInitDone = true;
            }
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): After Invoking kvsInit\n", __FUNCTION__, __LINE__);
        } while (ret_kvs != 0);
    }

    // kvs stream init
    if (false == m_iskvsStreamInitDone) {
        RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): Invoking kvsStreamInit \n", __FUNCTION__, __LINE__);
        ret_kvs = kvsStreamInit(recreateflag);
        if (true == ret_kvs) {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): kvsStreamInit success \n", __FUNCTION__, __LINE__);
            m_iskvsStreamInitDone = true;
        } else {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): FATAL : Max retry reached in kvsStreamInit exit process \n", __FUNCTION__, __LINE__);
            //cvr_close();
            //exit(0);
            return false;
        }
    }
    return true;
}

KVSFrameProcessor::KVSFrameProcessor() : m_iskvsInitDone(false), 
                                        m_iskvsStreamInitDone(false),
                                        m_kvsclip_audio(false),
                                        m_islogconfigdone(false) {
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): KVSFrameProcessor::constructor \n", __FUNCTION__,__LINE__);
}

void KVSFrameProcessor::InitFrameProcessor(const frameConfig& frameConfig) {
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): KVSFrameProcessor::InitFrameProcessor \n", __FUNCTION__,__LINE__);
    m_audioStatus = frameConfig._audioStatus;
    if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
        m_kvsclip_audio = true;
    } else {
        m_kvsclip_audio = false;
    }
    createkvsstream(false);
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): KVSFrameProcessor::InitFrameProcessor audio status %d\n", __FUNCTION__,__LINE__, m_kvsclip_audio);
}

void KVSFrameProcessor::updateFrameProcessorConfig(const _InitConfig& frameConfig) {
    RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): KVSFrameProcessor::updateFrameProcessorConfig \n", __FUNCTION__,__LINE__);
}


void KVSFrameProcessor::SetClipUploadStatusCallback(ICvrUploadStatusCallback* clipUploadStatusCallback) {
    RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR", "%s(%d): KVSFrameProcessor SetClipUploadStatusCallback call\n", __FUNCTION__, __LINE__);
    //m_clipUploadStatusCallback = clipUploadStatusCallback;
    m_data.clipstatuscallback = clipUploadStatusCallback;
}

void KVSFrameProcessor::toggleAudio(audioStatus val) {
    if ( m_audioStatus != val ) {
        m_audioStatus = val;
        if( audioStatus::AUDIO_ENABLED == m_audioStatus ) {
            m_kvsclip_audio = true;
        } else {
            m_kvsclip_audio = false;
        }
        m_iskvsStreamInitDone = false;
        RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): recreating stream as toggleAudio status is %d\n", __FUNCTION__, __LINE__,m_audioStatus);
        createkvsstream(true);

        while( 1 )  {
            if (m_data.stream_created) {
                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): stream created successfully\n", __FUNCTION__, __LINE__);
                break;
            } else {
                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): waiting for stream to be created\n", __FUNCTION__, __LINE__);
                sleep(2);
            }
        }
    }
}

FrameProcessingError KVSFrameProcessor::ProcessFrame(const EncodedFrame &&encodedFrame) {
    RDK_LOG(RDK_LOG_TRACE1, "LOG.RDK.CVR", "%s(%d): KVSFrameProcessor::ProcessFrame \n", __FUNCTION__,__LINE__);
    FrameProcessingError ret = FrameProcessingError::None;
    FRAME_FLAGS kinesis_video_flags = FRAME_FLAG_NONE;
    static int single_clip_size = 0;
    static int frame_dropped_count = 0;
    static int frame_dropped_flag = 0;
    static int streamerror_frame_dropped_count = 0;
    std::chrono::nanoseconds frametimestamp_nano;
    int track_id = 1;
    std::chrono::system_clock::time_point time_now;
    uint64_t fts;
    uint64_t ftsmillis;
    size_t buffer_size = 0;

    if (!m_data.stream_created) {
        streamerror_frame_dropped_count++;
        if ((streamerror_frame_dropped_count % 60) == 0) {
            RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): stream is not ready to process frames \n", __FUNCTION__, __LINE__);
        }
        return FrameProcessingError::InvalidFrame;
    } else {
        streamerror_frame_dropped_count = 0;
    }

    if ( encodedFrame.frameType != VideoAudioframeType::VIDEO_EOF ) {
        if (m_data.isstreamerror_reported) {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): Recreating stream : isstreamerror reported as TRUE : %d \n", __FUNCTION__, __LINE__, m_data.isstreamerror_reported);
            m_data.isstreamerror_reported = false;
            RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): recreating stream due to stream error \n", __FUNCTION__, __LINE__);
            m_iskvsStreamInitDone = false;
            createkvsstream(true);
        }

        if (frame_dropped_flag) {
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): Resetting stream : consecutive video clips failing flag as TRUE : %d frame_dropped_count: %d \n", __FUNCTION__, __LINE__, frame_dropped_flag, frame_dropped_count);
            frame_dropped_flag = 0;
            frame_dropped_count = 0;
            bool status = reset_stream();
            if (false == status) {
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Error in resetting stream : stream recreation will happen\n", __FUNCTION__, __LINE__);
                RDK_LOG( RDK_LOG_INFO,"LOG.RDK.CVR","%s(%d): recreating stream since stream reset failed \n", __FUNCTION__, __LINE__);
                m_iskvsStreamInitDone = false;
                createkvsstream(true);
            }
        }

        buffer_size = encodedFrame.frame->frameSize;
        if (!m_data.stream_started) {
            if (m_data.gkvsclip_audio) {
                m_data.kinesis_video_stream->start(std::string(DEFAULT_CODECID_AACAUDIO), DEFAULT_AUDIO_TRACKID);
            }
            m_data.stream_started = true;
            RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): Streaming Started \n", __FUNCTION__, __LINE__);
        }
        time_now = std::chrono::system_clock::now();
        fts = std::chrono::duration_cast<std::chrono::nanoseconds>(time_now.time_since_epoch()).count();
        ftsmillis = std::chrono::duration_cast<std::chrono::milliseconds>(time_now.time_since_epoch()).count();
    }

    if (m_data.first_frame) {
        // delete the files in the list in case of threshold limit
        if (m_data.clipmapwithtimecode.size() == CVR_THRESHHOLD_COUNT) {
            int ctr = 0;
            while (ctr < CVR_THRESHHOLD_COUNT) {
                std::map<uint64_t, std::string>::iterator it = m_data.clipmapwithtimecode.begin();
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d) Erasing %llu->%s timecode->clip from map\n",
                        __FUNCTION__, __LINE__, (*it).first, (*it).second.c_str());
                m_data.clipmapwithtimecode.erase(it);
                ctr++;
            }
        }

        // delete times in the list in case of threshold limit
        if (m_data.clipmapwithrealtime.size() == CVR_THRESHHOLD_COUNT) {
            int ctr = 0;
            while (ctr < CVR_THRESHHOLD_COUNT) {
                std::map<std::string, std::chrono::system_clock::time_point>::iterator it2 = m_data.clipmapwithrealtime.begin();
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d) Erasing %s->%llu clip->realtime from map\n",
                        __FUNCTION__, __LINE__, (*it2).first.c_str(), (*it2).second);
                m_data.clipmapwithrealtime.erase(it2);
                ctr++;
            }
        }

        // Insert new clip in map
        std::map<uint64_t, std::string>::iterator it;
        it = m_data.clipmapwithtimecode.find(encodedFrame.frameTimestamp);

        if (it == m_data.clipmapwithtimecode.end()) {
            for (auto &x : m_data.clipmapwithtimecode) {
                RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "Before Insert  Pending clips: clipName - %s timecode - %llu\n", x.second.c_str(), x.first);
            }
                
            m_data.clipmapwithtimecode.insert(std::pair<uint64_t, std::string>(encodedFrame.frameTimestamp, encodedFrame.clipName));
            
            for (auto &x : m_data.clipmapwithtimecode) {
                RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "After Insert Pending clips: clipName - %s timecode - %llu\n", x.second.c_str(), x.first);
            }
        }

        // Insert time at which first frame of clip was pushed
        std::map<std::string, std::chrono::system_clock::time_point>::iterator it2;
        it2 = m_data.clipmapwithrealtime.find(encodedFrame.clipName);
        if (it2 == m_data.clipmapwithrealtime.end()) {
            for (auto &x : m_data.clipmapwithrealtime)
                RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "Before Insert  time : clipName - %s realtime - %llu\n", x.first.c_str(), std::chrono::duration_cast<std::chrono::milliseconds>(x.second.time_since_epoch()).count());
            
            m_data.clipmapwithrealtime.insert(std::pair<std::string, std::chrono::system_clock::time_point>(encodedFrame.clipName, time_now) );
            
            for (auto &x : m_data.clipmapwithrealtime)
                RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "After Insert time : clipName - %s realtime - %llu\n", x.first.c_str(), std::chrono::duration_cast<std::chrono::milliseconds>(x.second.time_since_epoch()).count());
        }

        RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): kvs clip to server : %s \n", __FUNCTION__, __LINE__, encodedFrame.clipName.c_str());
        t2_event_s("KVS_INFO_ClipGen", "kvs clip to server :");
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "Setting the Key Frame flag (very first frame)\n");
        if ( (encodedFrame.frameType == VideoAudioframeType::VIDEO_IDR_FRAME) || (encodedFrame.frameType == VideoAudioframeType::VIDEO_I_FRAME)) {
            kinesis_video_flags = FRAME_FLAG_KEY_FRAME;
        }
        m_data.first_frame = false;
    } else {
        kinesis_video_flags = FRAME_FLAG_NONE;
        if ( encodedFrame.frameType == VideoAudioframeType::VIDEO_EOF ) {
            m_data.first_frame = true;
        }
    }

    frametimestamp_nano = std::chrono::milliseconds(encodedFrame.frameTimestamp);
    // EOF is marked at end of 16 sec fragment when CVR loop exits
    if ( encodedFrame.frameType == VideoAudioframeType::VIDEO_EOF ) {
        RDK_LOG(RDK_LOG_DEBUG, "LOG.RDK.CVR", "%s(%d): %s Sending EoFr\n", __FUNCTION__, __LINE__, encodedFrame.clipName.c_str());
        RDK_LOG(RDK_LOG_INFO, "LOG.RDK.CVR", "%s(%d): %s kvs clip size:%d\n", __FUNCTION__, __LINE__, encodedFrame.clipName.c_str(), single_clip_size);
        t2_event_s("KVSClipSize_split", "kvs clip size:");
        single_clip_size = 0;

        // compare clip sent time with clip persisted time to detect hang in application
        std::chrono::milliseconds cliptime_diff = std::chrono::duration_cast<std::chrono::milliseconds>(m_data.clip_senttokvssdk_time - m_data.lastclippersisted_time);
        m_data.clip_senttokvssdk_time = std::chrono::system_clock::now();

        // To maintain 60 seconds send/ack time gap and to avoid if the second clip's ack is delayed than sending
        if (cliptime_diff.count() > CVR_THRESHHOLD_COUNT_IN_MILLISECONDS) {
            RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Failed to get clip upload status - Timeout : %lld : attempt to reset stream \n", __FUNCTION__, __LINE__, cliptime_diff.count());
            t2_event_d("KVS_ERR_ClipUpldTO", 1);
            bool status = reset_stream();
            if (false == status) {
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Error in resetting stream : stream recreation will happen\n", __FUNCTION__, __LINE__);
                createkvsstream(true);
            }
        }
    } else {
        single_clip_size += buffer_size;
        if ( (encodedFrame.frameType == VideoAudioframeType::VIDEO_IDR_FRAME) || (encodedFrame.frameType == VideoAudioframeType::VIDEO_I_FRAME) ) {
            RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): [ IFRAME_ENCODER ] Timestamp %llu : \n", __FUNCTION__, __LINE__,frametimestamp_nano );
        } else if ( encodedFrame.frameType == VideoAudioframeType::VIDEO_P_FRAME ) {
            RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): [ PFRAME_ENCODER ] Timestamp %llu : \n", __FUNCTION__, __LINE__,frametimestamp_nano );
        } if ( encodedFrame.frameType == VideoAudioframeType::AUDIO_FRAME ) {
            track_id = 2 ;
            RDK_LOG( RDK_LOG_DEBUG,"LOG.RDK.CVR","%s(%d): [ AUDIO_ENCODER ] Timestamp %llu : \n", __FUNCTION__, __LINE__,frametimestamp_nano );
        }
        
        Frame frame;
        create_kinesis_video_frame(&frame, std::chrono::nanoseconds(frametimestamp_nano),std::chrono::nanoseconds(frametimestamp_nano), kinesis_video_flags, const_cast<uint8_t*>(encodedFrame.frame->frameData), buffer_size, track_id, fts);
        bool frameStatus = (m_data.kinesis_video_stream)->putFrame(frame);
        if (true != frameStatus) {
            if ((frame_dropped_count % 60) == 0) {
                RDK_LOG(RDK_LOG_ERROR, "LOG.RDK.CVR", "%s(%d): Error - Failed to put frame : frame_dropped_count : %d : clip_name : %s stream type : %d\n",
                        __FUNCTION__, __LINE__, frame_dropped_count, encodedFrame.clipName.c_str(), encodedFrame.frameType);
            }
            frame_dropped_count++;
            ret = FrameProcessingError::InvalidFrame;
        } else {
            frame_dropped_count = 0;
        }
    }

    // Frame drop logic
    // TBD - Logic need to change based on latest SDK where drop is counted based on SDK callback
    if (m_data.gkvsclip_audio) {
        if (frame_dropped_count > CVR_THRESHHOLD_FRAMEDROP_AUDIOVIDEO) {
            frame_dropped_flag = 1;
        }
    } else {
        if (frame_dropped_count > CVR_THRESHHOLD_FRAMEDROP_VIDEO) {
            frame_dropped_flag = 1;
        }
    }
    return ret;
}
