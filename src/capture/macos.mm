#include "source.h"
#import <AVFoundation/AVFoundation.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <algorithm>
#include <cstring>

// The delegate owns the queue independently of the public handle. Pending
// dispatch blocks can finish safely after stop() or a permission timeout.
@interface AvfAudioSink
    : NSObject <SCStreamOutput, SCStreamDelegate,
                AVCaptureAudioDataOutputSampleBufferDelegate> {
@public
  std::shared_ptr<avf::CaptureQueue> queue;
}
@end

@implementation AvfAudioSink
- (void)consume:(CMSampleBufferRef)sample {
  if (!CMSampleBufferDataIsReady(sample))
    return;
  auto frames = CMSampleBufferGetNumSamples(sample);
  if (frames <= 0)
    return;
  auto description = CMSampleBufferGetFormatDescription(sample);
  auto *fmt =
      description
          ? CMAudioFormatDescriptionGetStreamBasicDescription(description)
          : nullptr;
  auto channels = queue->format.channels;
  if (!fmt || fmt->mFormatID != kAudioFormatLinearPCM ||
      !(fmt->mFormatFlags & kAudioFormatFlagIsFloat) ||
      fmt->mBitsPerChannel != 32 ||
      fmt->mChannelsPerFrame != unsigned(channels) ||
      fmt->mSampleRate != 48000) {
    queue->fail("unexpected macOS capture format");
    return;
  }
  alignas(AudioBufferList)
      uint8_t storage[sizeof(AudioBufferList) + sizeof(AudioBuffer)]{};
  auto *list = reinterpret_cast<AudioBufferList *>(storage);
  CMBlockBufferRef owner = nullptr;
  auto status = CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
      sample, nullptr, list, sizeof(storage), nullptr, nullptr, 0, &owner);
  if (status != noErr) {
    queue->fail("read macOS audio buffers", status);
    return;
  }
  const uint8_t *planes[2]{};
  bool valid =
      list->mNumberBuffers == unsigned(channels) || list->mNumberBuffers == 1;
  for (unsigned i = 0; valid && i < list->mNumberBuffers; ++i) {
    const auto &b = list->mBuffers[i];
    auto width = list->mNumberBuffers == 1 ? channels : 1;
    valid = b.mData && b.mNumberChannels == unsigned(width) &&
            size_t(frames) <= b.mDataByteSize / sizeof(float) / width;
    planes[i] = static_cast<const uint8_t *>(b.mData);
  }
  if (!valid)
    queue->fail("invalid macOS audio buffer");
  else if (channels == 2 && list->mNumberBuffers == 1) {
    // ScreenCaptureKit can deliver either packed or planar stereo.
    float left[512], right[512];
    const uint8_t *split[] = {reinterpret_cast<uint8_t *>(left),
                              reinterpret_cast<uint8_t *>(right)};
    auto *src = reinterpret_cast<const float *>(planes[0]);
    while (frames > 0) {
      auto n = std::min<CMItemCount>(frames, 512);
      for (CMItemCount i = 0; i < n; i++) {
        left[i] = *src++;
        right[i] = *src++;
      }
      queue->push(split, n);
      frames -= n;
    }
  } else
    queue->push(planes, frames);
  if (owner)
    CFRelease(owner);
}
- (void)stream:(SCStream *)stream
    didOutputSampleBuffer:(CMSampleBufferRef)buffer
                   ofType:(SCStreamOutputType)type {
  if (@available(macOS 13.0, *)) {
    if (type == SCStreamOutputTypeAudio)
      [self consume:buffer];
  }
}
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error {
  queue->fail(error.localizedDescription.UTF8String, int(error.code));
}
- (void)captureOutput:(AVCaptureOutput *)output
    didOutputSampleBuffer:(CMSampleBufferRef)buffer
           fromConnection:(AVCaptureConnection *)connection {
  [self consume:buffer];
}
@end

namespace avf {
namespace {
constexpr auto system_id = "system";
void wait_for(dispatch_semaphore_t done, const char *operation) {
  require(dispatch_semaphore_wait(
              done, dispatch_time(DISPATCH_TIME_NOW, 30LL * NSEC_PER_SEC)) == 0,
          operation, AVF_ERROR_IO);
}
void check_error(NSError *error) {
  if (error)
    throw Error(AVF_ERROR_IO, error.localizedDescription.UTF8String,
                int(error.code));
}
NSArray<AVCaptureDevice *> *microphones() {
  return [AVCaptureDevice devicesWithMediaType:AVMediaTypeAudio];
}
class MacSource final : public CaptureSource {
  AvfAudioSink *sink = nil;
  SCStream *stream = nil;
  AVCaptureSession *session = nil;
  id observer = nil;
  dispatch_queue_t callbacks =
      dispatch_queue_create("avioflow.capture", DISPATCH_QUEUE_SERIAL);

public:
  ~MacSource() override { stop(); }
  void stop() noexcept override {
    @autoreleasepool {
      if (queue)
        queue->stop();
      if (observer) {
        [[NSNotificationCenter defaultCenter] removeObserver:observer];
        observer = nil;
      }
      if (session) {
        [session stopRunning];
        session = nil;
      }
      if (@available(macOS 13.0, *)) {
        if (stream) {
          [stream stopCaptureWithCompletionHandler:^(NSError *){
          }];
          stream = nil;
        }
      }
    }
  }
  void start(const AvfCaptureOptions &o) {
    bool system = o.device_id ? std::strcmp(o.device_id, system_id) == 0
                              : o.source == AVF_CAPTURE_SYSTEM;
    AvfAudioFormat format{AVF_SAMPLE_FMT_F32, AVF_LAYOUT_PLANAR, 48000,
                          system ? 2 : 1, system ? 3ULL : 4ULL};
    queue = std::make_shared<CaptureQueue>(format, o.buffer_ms);
    sink = [AvfAudioSink new];
    sink->queue = queue;
    if (!system) {
      microphone(o.device_id);
      return;
    }
    if (@available(macOS 13.0, *)) {
      desktop();
      return;
    }
    throw Error(AVF_ERROR_UNSUPPORTED,
                "system audio requires macOS 13 or later");
  }

private:
  void desktop() API_AVAILABLE(macos(13.0)) {
    auto loaded = dispatch_semaphore_create(0);
    __block SCDisplay *display = nil;
    __block NSError *failure = nil;
    [SCShareableContent
        getShareableContentExcludingDesktopWindows:YES
                               onScreenWindowsOnly:YES
                                 completionHandler:^(
                                     SCShareableContent *content,
                                     NSError *error) {
                                   display = content.displays.firstObject;
                                   failure = error;
                                   dispatch_semaphore_signal(loaded);
                                 }];
    wait_for(loaded, "screen recording permission timed out");
    check_error(failure);
    require(display, "no display available for system audio", AVF_ERROR_IO);
    auto *filter = [[SCContentFilter alloc] initWithDisplay:display
                                           excludingWindows:@[]];
    auto *config = [SCStreamConfiguration new];
    config.capturesAudio = YES;
    config.sampleRate = 48000;
    config.channelCount = 2;
    config.width = 2;
    config.height = 2;
    config.minimumFrameInterval = CMTimeMake(1, 1);
    stream = [[SCStream alloc] initWithFilter:filter
                                configuration:config
                                     delegate:sink];
    NSError *error = nil;
    if (![stream addStreamOutput:sink
                            type:SCStreamOutputTypeAudio
              sampleHandlerQueue:callbacks
                           error:&error]) {
      check_error(error);
      throw Error(AVF_ERROR_IO, "attach system audio output");
    }
    auto started = dispatch_semaphore_create(0);
    [stream startCaptureWithCompletionHandler:^(NSError *e) {
      failure = e;
      dispatch_semaphore_signal(started);
    }];
    wait_for(started, "start system audio timed out");
    check_error(failure);
  }
  void microphone(const char *uid) {
    require([[NSBundle mainBundle]
                objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"] !=
                nil,
            "set NSMicrophoneUsageDescription in Info.plist", AVF_ERROR_IO);
    if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] ==
        AVAuthorizationStatusNotDetermined) {
      auto done = dispatch_semaphore_create(0);
      [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                               completionHandler:^(BOOL) {
                                 dispatch_semaphore_signal(done);
                               }];
      wait_for(done, "microphone permission timed out");
    }
    require(
        [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] ==
            AVAuthorizationStatusAuthorized,
        "microphone access denied", AVF_ERROR_IO);
    AVCaptureDevice *device =
        uid ? [AVCaptureDevice
                  deviceWithUniqueID:[NSString stringWithUTF8String:uid]]
            : [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeAudio];
    require(device && [device hasMediaType:AVMediaTypeAudio],
            "microphone not found", AVF_ERROR_IO);
    NSError *error = nil;
    auto *input = [AVCaptureDeviceInput deviceInputWithDevice:device
                                                        error:&error];
    check_error(error);
    session = [AVCaptureSession new];
    require(input && [session canAddInput:input], "cannot attach microphone",
            AVF_ERROR_IO);
    [session addInput:input];
    auto *audio = [AVCaptureAudioDataOutput new];
    audio.audioSettings = @{
      AVFormatIDKey : @(kAudioFormatLinearPCM),
      AVSampleRateKey : @48000,
      AVNumberOfChannelsKey : @1,
      AVLinearPCMBitDepthKey : @32,
      AVLinearPCMIsFloatKey : @YES,
      AVLinearPCMIsBigEndianKey : @NO
    };
    [audio setSampleBufferDelegate:sink queue:callbacks];
    require([session canAddOutput:audio], "cannot attach microphone output",
            AVF_ERROR_IO);
    [session addOutput:audio];
    auto q = queue;
    observer = [[NSNotificationCenter defaultCenter]
        addObserverForName:AVCaptureSessionRuntimeErrorNotification
                    object:session
                     queue:nil
                usingBlock:^(NSNotification *note) {
                  NSError *e = note.userInfo[AVCaptureSessionErrorKey];
                  q->fail("microphone capture interrupted", int(e.code));
                }];
    [session startRunning];
    require(session.isRunning, "microphone did not start", AVF_ERROR_IO);
  }
};
}
std::unique_ptr<CaptureSource> open_capture(const AvfCaptureOptions &options) {
  @autoreleasepool {
    @try {
      auto source = std::make_unique<MacSource>();
      source->start(options);
      return source;
    } @catch (NSException *e) {
      throw Error(AVF_ERROR_IO, e.reason.UTF8String);
    }
  }
}
void capture_devices(AvfCaptureVisitor visit, void *user) {
  @autoreleasepool {
    if (@available(macOS 13.0, *))
      visit(AVF_CAPTURE_SYSTEM, system_id, "System Audio", user);
    for (AVCaptureDevice *device in microphones())
      visit(AVF_CAPTURE_MICROPHONE, device.uniqueID.UTF8String,
            device.localizedName.UTF8String, user);
  }
}
}
