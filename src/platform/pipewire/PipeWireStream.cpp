#include "AudioConducker/platform/pipewire/PipeWireStream.h"

#include <iostream>

namespace AudioConducker{

PipeWireStream::PipeWireStream(PipeWireContext& context, StreamId id, ActivityCallback activityCallback): 
                                context_(context), id_(id), activityCallback_(std::move(activityCallback)){
    struct pw_properties* props = pw_properties_new(
                                    PW_KEY_MEDIA_TYPE, "Audio",
                                    PW_KEY_MEDIA_CATEGORY, "Capture",
                                    PW_KEY_MEDIA_ROLE, "Music",
                                    PW_KEY_NODE_NAME, "AudioConducker-monitor",
                                    "node.dont-fallback", "true",
                                    "node.dont-move", "true",
                                    PW_KEY_NODE_DONT_RECONNECT, "true",
                                    nullptr
                                );


    stream_ = pw_stream_new_simple(
                pw_main_loop_get_loop(context_.getMainLoop()),
                "AudioConducker-stream",
                props,
                &stream_events_,
                this
            );

}

PipeWireStream::~PipeWireStream(){
    if(stream_){
        pw_stream_destroy(stream_);
        stream_ = nullptr;
    }
}

void PipeWireStream::connect(StreamId id){
    if (!stream_) {
        spdlog::warn("Unable to create capture stream for node {}", id);
        return;
    }
    const struct spa_pod *params[1];
    uint32_t n_params = 0; 
    uint8_t buffer[1024];
    struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(buffer, sizeof(buffer));
    struct spa_audio_info_raw info = SPA_AUDIO_INFO_RAW_INIT( .format = SPA_AUDIO_FORMAT_F32 );

    params[n_params++] = spa_format_audio_raw_build(
                            &builder, 
                            SPA_PARAM_EnumFormat, 
                            &info
                        );
    
    int result = pw_stream_connect(
        stream_, 
        PW_DIRECTION_INPUT, 
        id, 
        static_cast<pw_stream_flags>(
            PW_STREAM_FLAG_AUTOCONNECT | 
            PW_STREAM_FLAG_MAP_BUFFERS
        ),
        params,
        n_params
    );

    spdlog::debug("[PipeWireStream] connect result = {}", result);
    spdlog::debug("[PipeWireStream] stream state = {}", pw_stream_state_as_string(pw_stream_get_state(stream_, nullptr)));

    if(result < 0){
        std::cerr << "Failed to connect stream: " << result << '\n';
    }
}


void PipeWireStream::on_process(void* userdata){
    auto pwStream = static_cast<PipeWireStream*>(userdata);
    
    pwStream->process();
}

void PipeWireStream::process(){

    struct pw_buffer* pw_buff;
    struct spa_buffer* spa_buff;
    float *samples;
    uint32_t n_samples;

    if((pw_buff = pw_stream_dequeue_buffer(stream_)) == nullptr){
        std::cerr << "No buffer available\n";
        return;
    }
    spa_buff = pw_buff->buffer;
    if (spa_buff->n_datas == 0 || !spa_buff->datas[0].data || !spa_buff->datas[0].chunk ||
        spa_buff->datas[0].maxsize == 0) {
        pw_stream_queue_buffer(stream_, pw_buff);
        return;
    }

    const auto& data = spa_buff->datas[0];
    const auto offset = data.chunk->offset % data.maxsize;
    samples = reinterpret_cast<float*>(static_cast<char*>(data.data) + offset);
    n_samples = std::min(data.chunk->size, data.maxsize - offset) / sizeof(float);

    bool active = detector_.process(samples, n_samples);

    if(active != lastActive_){
        lastActive_ = active;
        
        if(activityCallback_){
            activityCallback_(id_, active);
        }
    }

    
    static uint64_t processCount = 0;
    processCount++;
    if (processCount % 100 == 0) {
        spdlog::trace(
            "PipeWireStream {} processed {} buffers, rms = {} active = {}",
            id_,
            processCount,
            detector_.getRMS(samples, n_samples),
            (active ? "yes" : "no")
        );
    }

    pw_stream_queue_buffer(stream_, pw_buff);
}

void PipeWireStream::on_state_changed(void *data, pw_stream_state old, pw_stream_state state, const char *error){
    spdlog::trace("Stream state: {}", pw_stream_state_as_string(state));

    auto* monitor = static_cast<PipeWireStream*>(data);
    if (state != PW_STREAM_STATE_STREAMING && monitor->lastActive_) {
        monitor->lastActive_ = false;
        if (monitor->activityCallback_) monitor->activityCallback_(monitor->id_, false);
    }

    if (error)
        std::cerr << "Error: " << error << '\n';
}


void PipeWireStream::on_stream_param_changed(void *_data, uint32_t id, const struct spa_pod *param){
    auto pwStream = static_cast<PipeWireStream*>(_data);

    if(param == nullptr){
        return;
    }

    if(id != SPA_PARAM_Format){
        return;
    }

    if(spa_format_parse(param, &pwStream->format_.media_type, &pwStream->format_.media_subtype) < 0){
        return;
    }

    if(pwStream->format_.media_type != SPA_MEDIA_TYPE_audio || pwStream->format_.media_subtype != SPA_MEDIA_SUBTYPE_raw){
        return;
    }

    spa_format_audio_raw_parse(param, &pwStream->format_.info.raw);
    spdlog::trace("Capturing rate: {}, Channels: {}", pwStream->format_.info.raw.rate, pwStream->format_.info.raw.channels);
}


const struct pw_stream_events PipeWireStream::stream_events_ = {
    .version = PW_VERSION_STREAM_EVENTS,
    .state_changed = on_state_changed,
    .param_changed = on_stream_param_changed,
    .process = on_process,
};

} // namespace AudioConducker
