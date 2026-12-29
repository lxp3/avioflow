use avioflow::*;
const WAV: &str = "../public/wavs/zh-s16.wav";
#[test]
fn parallel() -> Result<()> {
    let workers: Vec<_> = (0..4)
        .map(|i| {
            std::thread::spawn(move || -> Result<()> {
                let key = format!("invalid_{i}");
                let opts = EncodeOptions {
                    codec_options: [(key.clone(), "1".into())].into(),
                    ..Default::default()
                };
                let Err(error) = AudioEncoder::memory(&opts) else {
                    panic!("invalid option accepted")
                };
                assert!(error.message.contains(&key));
                let a = load_audio(WAV, &Default::default())?;
                assert_eq!(a.frames(), 89472);
                assert_eq!(probe(WAV)?.streams[0].sample_rate, 16000);
                use SampleFormat::*;
                for dtype in [U8, S16, S32, S64, F32, F64] {
                    let b = convert_audio(
                        &a,
                        Format {
                            dtype,
                            ..Default::default()
                        },
                    )?;
                    assert_eq!(b.format.dtype, dtype);
                    assert_eq!(b.frames(), a.frames());
                }
                let mut e = AudioEncoder::memory(&EncodeOptions {
                    container: "flac".into(),
                    ..Default::default()
                })?;
                e.write(&a)?;
                e.finish()?;
                let mut d = AudioDecoder::memory(e.bytes()?, &Default::default())?;
                assert_eq!(d.read_all(0.)?.data, a.data);
                d.seek(0.)?;
                assert_eq!(d.read_all(0.1)?.frames(), 1600);
                let dir = tempfile::tempdir().unwrap();
                save_audio(
                    dir.path().join("out.wav").to_str().unwrap(),
                    &a,
                    &Default::default(),
                )?;
                Ok(())
            })
        })
        .collect();
    for w in workers {
        w.join().unwrap()?
    }
    Ok(())
}
#[test]
fn stream() -> Result<()> {
    assert!(AudioEncoder::memory(&EncodeOptions {
        compression_level: Some(-2),
        ..Default::default()
    })
    .is_err());
    let mut d = AudioDecoder::stream(&DecodeOptions {
        input_format: "s16le".into(),
        input_sample_rate: 16000,
        input_channels: 1,
        ..Default::default()
    })?;
    assert!(matches!(d.read()?, Read::NeedInput));
    d.feed(&[0; 320])?;
    d.finish_input()?;
    let Read::Frame(a) = d.read()? else {
        panic!("frame required")
    };
    assert!(matches!(d.read()?, Read::Eof));
    let mut c = AudioConverter::new(Format {
        sample_rate: 8000,
        ..Default::default()
    })?;
    assert_eq!(c.process(&a)?.frames() + c.finish()?.unwrap().frames(), 80);
    Ok(())
}
