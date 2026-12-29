//! Interleaved native-endian PCM. Each handle is owned by one caller at a time.
//! Move independent handles to worker threads. Returned audio owns its bytes.
mod ffi;
use ffi::*;
use std::{
    collections::BTreeMap,
    ffi::{c_char, CStr, CString},
    ptr, slice,
};

#[derive(Debug)]
pub struct Error {
    pub code: i32,
    pub native: i32,
    pub message: String,
}
impl std::fmt::Display for Error {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(&self.message)
    }
}
impl std::error::Error for Error {}
pub type Result<T> = std::result::Result<T, Error>;
fn invalid(msg: &str) -> Error {
    Error {
        code: -1,
        native: 0,
        message: msg.into(),
    }
}
fn string(s: &str) -> Result<CString> {
    CString::new(s).map_err(|_| invalid("embedded NUL"))
}
fn optional(s: &CString) -> *const c_char {
    if s.as_bytes().is_empty() {
        ptr::null()
    } else {
        s.as_ptr()
    }
}
unsafe fn text(s: *const c_char) -> String {
    if s.is_null() {
        String::new()
    } else {
        CStr::from_ptr(s).to_string_lossy().into_owned()
    }
}
fn check(code: i32) -> Result<()> {
    if code < 0 {
        unsafe {
            Err(Error {
                code,
                native: avf_last_native_error(),
                message: text(avf_last_error()),
            })
        }
    } else {
        Ok(())
    }
}

#[derive(Default, Debug, Copy, Clone, PartialEq, Eq)]
#[repr(i32)]
pub enum SampleFormat {
    #[default]
    Auto,
    U8,
    S16,
    S32,
    F32,
    F64,
    S64,
}
#[derive(Default, Debug, Copy, Clone, PartialEq, Eq)]
pub struct Format {
    pub dtype: SampleFormat,
    pub sample_rate: i32,
    pub channels: i32,
    pub channel_mask: u64,
}
impl Format {
    fn raw(self) -> AudioFormat {
        AudioFormat {
            dtype: self.dtype as i32,
            layout: 1,
            rate: self.sample_rate,
            channels: self.channels,
            mask: self.channel_mask,
        }
    }
    fn stride(self) -> usize {
        if !(1..=64).contains(&self.channels) {
            return 0;
        }
        [0, 1, 2, 4, 4, 8, 8][self.dtype as usize] * self.channels as usize
    }
}
#[derive(Debug, PartialEq, Eq)]
pub struct Audio {
    pub format: Format,
    pub data: Vec<u8>,
}
impl Audio {
    pub fn frames(&self) -> usize {
        self.data
            .len()
            .checked_div(self.format.stride())
            .unwrap_or(0)
    }
    fn view(&self) -> Result<AudioView> {
        let stride = self.format.stride();
        if stride == 0 || self.frames() * stride != self.data.len() {
            return Err(invalid("invalid PCM frame size"));
        }
        let mut v = AudioView {
            format: self.format.raw(),
            frames: self.frames() as i64,
            planes: [ptr::null(); 64],
            sizes: [0; 64],
        };
        v.planes[0] = self.data.as_ptr();
        v.sizes[0] = self.data.len();
        Ok(v)
    }
}
fn audio(p: *mut AudioBuffer) -> Result<Audio> {
    if p.is_null() {
        return Err(invalid("missing audio buffer"));
    }
    // The C view and its planes live until avf_audio_free.
    unsafe {
        let v = &*avf_audio_view(p);
        let f = v.format;
        let data = if v.frames == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(v.planes[0], v.sizes[0]).to_vec()
        };
        avf_audio_free(p);
        use SampleFormat::*;
        let dtype = match f.dtype {
            0 => Auto,
            1 => U8,
            2 => S16,
            3 => S32,
            4 => F32,
            5 => F64,
            6 => S64,
            _ => return Err(invalid("unknown sample format")),
        };
        Ok(Audio {
            format: Format {
                dtype,
                sample_rate: f.rate,
                channels: f.channels,
                channel_mask: f.mask,
            },
            data,
        })
    }
}

#[derive(Debug)]
pub struct Stream {
    pub index: i32,
    pub is_default: bool,
    pub media_type: String,
    pub codec: String,
    pub language: String,
    pub sample_rate: i32,
    pub channels: i32,
    pub bit_rate: i64,
    pub duration: f64,
}
#[derive(Debug)]
pub struct Metadata {
    pub container: String,
    pub duration: f64,
    pub streams: Vec<Stream>,
}
unsafe fn metadata(p: *mut MediaInfo) -> Metadata {
    let streams = (0..avf_media_count(p))
        .map(|i| {
            let s = &*avf_media_stream(p, i);
            Stream {
                index: s.index,
                is_default: s.default != 0,
                media_type: text(s.media_type),
                codec: text(s.codec),
                language: text(s.language),
                sample_rate: s.rate,
                channels: s.channels,
                bit_rate: s.bit_rate,
                duration: s.duration,
            }
        })
        .collect();
    let m = Metadata {
        container: text(avf_media_container(p)),
        duration: avf_media_duration(p),
        streams,
    };
    avf_media_free(p);
    m
}
pub fn probe(path: &str) -> Result<Metadata> {
    let path = string(path)?;
    let mut p = ptr::null_mut();
    unsafe {
        check(avf_probe(path.as_ptr(), &mut p))?;
        Ok(metadata(p))
    }
}

macro_rules! handle {
    ($name:ident,$raw:ty,$free:ident) => {
        pub struct $name(*mut $raw);
        // SAFETY: exclusive ownership, no callbacks or thread-affine state.
        // The raw pointer keeps the handle !Sync.
        unsafe impl Send for $name {}
        impl Drop for $name {
            fn drop(&mut self) {
                unsafe { $free(self.0) }
            }
        }
    };
}
handle!(AudioDecoder, Decoder, avf_decoder_free);
handle!(AudioEncoder, Encoder, avf_encoder_free);
handle!(AudioConverter, Converter, avf_converter_free);

#[derive(Default)]
pub struct DecodeOptions {
    pub output: Format,
    pub input_format: String,
    pub input_sample_rate: i32,
    pub input_channels: i32,
    pub stream_index: Option<i32>,
}
#[derive(Debug)]
pub enum Read {
    Frame(Audio),
    NeedInput,
    Eof,
}
impl AudioDecoder {
    fn create(
        o: &DecodeOptions,
        open: impl FnOnce(&ffi::DecodeOptions, *mut *mut Decoder) -> i32,
    ) -> Result<Self> {
        let input = string(&o.input_format)?;
        let opts = ffi::DecodeOptions {
            output: o.output.raw(),
            input: optional(&input),
            rate: o.input_sample_rate,
            channels: o.input_channels,
            stream: o.stream_index.unwrap_or(0),
            select: o.stream_index.is_some() as i32,
        };
        let mut p = ptr::null_mut();
        check(open(&opts, &mut p))?;
        Ok(Self(p))
    }
    pub fn open(path: &str, o: &DecodeOptions) -> Result<Self> {
        let path = string(path)?;
        Self::create(o, |opts, p| unsafe {
            avf_decoder_open(path.as_ptr(), opts, p)
        })
    }
    pub fn memory(data: &[u8], o: &DecodeOptions) -> Result<Self> {
        Self::create(o, |opts, p| unsafe {
            avf_decoder_memory(data.as_ptr(), data.len(), 0, opts, p)
        })
    }
    pub fn stream(o: &DecodeOptions) -> Result<Self> {
        Self::create(o, |opts, p| unsafe { avf_decoder_stream(opts, p) })
    }
    pub fn feed(&mut self, data: &[u8]) -> Result<()> {
        check(unsafe { avf_decoder_feed(self.0, data.as_ptr(), data.len()) })
    }
    pub fn finish_input(&mut self) -> Result<()> {
        check(unsafe { avf_decoder_finish_input(self.0) })
    }
    pub fn seek(&mut self, seconds: f64) -> Result<()> {
        check(unsafe { avf_decoder_seek(self.0, seconds) })
    }
    pub fn info(&mut self) -> Result<Metadata> {
        let mut p = ptr::null_mut();
        unsafe {
            check(avf_decoder_info(self.0, &mut p))?;
            Ok(metadata(p))
        }
    }
    pub fn read(&mut self) -> Result<Read> {
        let mut p = ptr::null_mut();
        match unsafe { avf_decoder_read(self.0, &mut p) } {
            1 => Ok(Read::NeedInput),
            2 => Ok(Read::Eof),
            status => {
                check(status)?;
                Ok(Read::Frame(audio(p)?))
            }
        }
    }
    pub fn read_all(&mut self, stop: f64) -> Result<Audio> {
        let mut p = ptr::null_mut();
        check(unsafe { avf_decoder_read_all(self.0, stop, &mut p) })?;
        audio(p)
    }
}
pub fn load_audio(path: &str, o: &DecodeOptions) -> Result<Audio> {
    AudioDecoder::open(path, o)?.read_all(0.)
}

#[derive(Default)]
pub struct EncodeOptions {
    pub output: Format,
    pub codec: String,
    pub container: String,
    pub bit_rate: i64,
    pub overwrite: bool,
    pub compression_level: Option<i32>,
    pub codec_options: BTreeMap<String, String>,
}
impl AudioEncoder {
    pub fn open(path: &str, o: &EncodeOptions) -> Result<Self> {
        Self::create(Some(string(path)?), o)
    }
    pub fn memory(o: &EncodeOptions) -> Result<Self> {
        Self::create(None, o)
    }
    fn create(path: Option<CString>, o: &EncodeOptions) -> Result<Self> {
        let codec = string(&o.codec)?;
        let container = string(&o.container)?;
        let pairs = o
            .codec_options
            .iter()
            .map(|(k, v)| Ok((string(k)?, string(v)?)))
            .collect::<Result<Vec<_>>>()?;
        let options: Vec<_> = pairs
            .iter()
            .map(|(k, v)| CodecOption {
                key: k.as_ptr(),
                value: v.as_ptr(),
            })
            .collect();
        let mut output = o.output.raw();
        output.layout = 2;
        let opts = ffi::EncodeOptions {
            codec: optional(&codec),
            container: optional(&container),
            bit_rate: o.bit_rate,
            output,
            overwrite: o.overwrite as i32,
            level: o.compression_level.unwrap_or(-1),
            options: options.as_ptr(),
            count: options.len(),
        };
        let mut p = ptr::null_mut();
        check(unsafe {
            avf_encoder_open(
                path.as_ref().map_or(ptr::null(), |s| s.as_ptr()),
                &opts,
                &mut p,
            )
        })?;
        Ok(Self(p))
    }
    pub fn write(&mut self, a: &Audio) -> Result<()> {
        check(unsafe { avf_encoder_write(self.0, &a.view()?) })
    }
    pub fn finish(&mut self) -> Result<()> {
        check(unsafe { avf_encoder_finish(self.0) })
    }
    pub fn bytes(&self) -> Result<&[u8]> {
        let mut size = 0;
        unsafe {
            let p = avf_encoder_bytes(self.0, &mut size);
            if p.is_null() {
                return Err(invalid("finish memory encoder first"));
            }
            Ok(slice::from_raw_parts(p, size))
        }
    }
}
pub fn save_audio(path: &str, a: &Audio, o: &EncodeOptions) -> Result<()> {
    let mut e = AudioEncoder::open(path, o)?;
    e.write(a)?;
    e.finish()
}
impl AudioConverter {
    pub fn new(target: Format) -> Result<Self> {
        let mut p = ptr::null_mut();
        check(unsafe { avf_converter_new(target.raw(), &mut p) })?;
        Ok(Self(p))
    }
    pub fn process(&mut self, a: &Audio) -> Result<Audio> {
        let mut p = ptr::null_mut();
        check(unsafe { avf_converter_process(self.0, &a.view()?, &mut p) })?;
        audio(p)
    }
    pub fn finish(&mut self) -> Result<Option<Audio>> {
        let mut p = ptr::null_mut();
        check(unsafe { avf_converter_finish(self.0, &mut p) })?;
        if p.is_null() {
            Ok(None)
        } else {
            audio(p).map(Some)
        }
    }
}
pub fn convert_audio(a: &Audio, target: Format) -> Result<Audio> {
    let mut p = ptr::null_mut();
    check(unsafe { avf_convert_audio(&a.view()?, target.raw(), &mut p) })?;
    audio(p)
}
