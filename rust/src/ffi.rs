//! Private C ABI declarations from avioflow/c_api.h.
use std::ffi::c_char;
#[repr(C)]
pub struct Decoder {
    _opaque: [u8; 0],
}
#[repr(C)]
pub struct Encoder {
    _opaque: [u8; 0],
}
#[repr(C)]
pub struct Converter {
    _opaque: [u8; 0],
}
#[repr(C)]
pub struct MediaInfo {
    _opaque: [u8; 0],
}
#[repr(C)]
pub struct AudioBuffer {
    _opaque: [u8; 0],
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct AudioFormat {
    pub dtype: i32,
    pub layout: i32,
    pub rate: i32,
    pub channels: i32,
    pub mask: u64,
}
#[repr(C)]
pub struct AudioView {
    pub format: AudioFormat,
    pub frames: i64,
    pub planes: [*const u8; 64],
    pub sizes: [usize; 64],
}
#[repr(C)]
pub struct DecodeOptions {
    pub output: AudioFormat,
    pub input: *const c_char,
    pub rate: i32,
    pub channels: i32,
    pub stream: i32,
    pub select: i32,
}
#[repr(C)]
pub struct CodecOption {
    pub key: *const c_char,
    pub value: *const c_char,
}
#[repr(C)]
pub struct EncodeOptions {
    pub codec: *const c_char,
    pub container: *const c_char,
    pub bit_rate: i64,
    pub output: AudioFormat,
    pub overwrite: i32,
    pub level: i32,
    pub options: *const CodecOption,
    pub count: usize,
}
#[repr(C)]
pub struct StreamInfo {
    pub index: i32,
    pub default: i32,
    pub media_type: *const c_char,
    pub codec: *const c_char,
    pub language: *const c_char,
    pub rate: i32,
    pub channels: i32,
    pub bit_rate: i64,
    pub duration: f64,
}
extern "C" {
    pub fn avf_last_error() -> *const c_char;
    pub fn avf_last_native_error() -> i32;
    pub fn avf_probe(arg0: *const c_char, arg1: *mut *mut MediaInfo) -> i32;
    pub fn avf_media_free(arg0: *mut MediaInfo);
    pub fn avf_media_container(arg0: *const MediaInfo) -> *const c_char;
    pub fn avf_media_duration(arg0: *const MediaInfo) -> f64;
    pub fn avf_media_count(arg0: *const MediaInfo) -> usize;
    pub fn avf_media_stream(arg0: *const MediaInfo, arg1: usize) -> *const StreamInfo;
    pub fn avf_audio_view(arg0: *const AudioBuffer) -> *const AudioView;
    pub fn avf_audio_free(arg0: *mut AudioBuffer);
    pub fn avf_decoder_open(
        arg0: *const c_char,
        arg1: *const DecodeOptions,
        arg2: *mut *mut Decoder,
    ) -> i32;
    pub fn avf_decoder_memory(
        arg0: *const u8,
        arg1: usize,
        arg2: i32,
        arg3: *const DecodeOptions,
        arg4: *mut *mut Decoder,
    ) -> i32;
    pub fn avf_decoder_stream(arg0: *const DecodeOptions, arg1: *mut *mut Decoder) -> i32;
    pub fn avf_decoder_feed(arg0: *mut Decoder, arg1: *const u8, arg2: usize) -> i32;
    pub fn avf_decoder_finish_input(arg0: *mut Decoder) -> i32;
    pub fn avf_decoder_info(arg0: *mut Decoder, arg1: *mut *mut MediaInfo) -> i32;
    pub fn avf_decoder_read(arg0: *mut Decoder, arg1: *mut *mut AudioBuffer) -> i32;
    pub fn avf_decoder_seek(arg0: *mut Decoder, arg1: f64) -> i32;
    pub fn avf_decoder_read_all(arg0: *mut Decoder, arg1: f64, arg2: *mut *mut AudioBuffer) -> i32;
    pub fn avf_decoder_free(arg0: *mut Decoder);
    pub fn avf_converter_new(arg0: AudioFormat, arg1: *mut *mut Converter) -> i32;
    pub fn avf_converter_process(
        arg0: *mut Converter,
        arg1: *const AudioView,
        arg2: *mut *mut AudioBuffer,
    ) -> i32;
    pub fn avf_converter_finish(arg0: *mut Converter, arg1: *mut *mut AudioBuffer) -> i32;
    pub fn avf_converter_free(arg0: *mut Converter);
    pub fn avf_convert_audio(
        arg0: *const AudioView,
        arg1: AudioFormat,
        arg2: *mut *mut AudioBuffer,
    ) -> i32;
    pub fn avf_encoder_open(
        arg0: *const c_char,
        arg1: *const EncodeOptions,
        arg2: *mut *mut Encoder,
    ) -> i32;
    pub fn avf_encoder_write(arg0: *mut Encoder, arg1: *const AudioView) -> i32;
    pub fn avf_encoder_finish(arg0: *mut Encoder) -> i32;
    pub fn avf_encoder_bytes(arg0: *const Encoder, arg1: *mut usize) -> *const u8;
    pub fn avf_encoder_free(arg0: *mut Encoder);
}
