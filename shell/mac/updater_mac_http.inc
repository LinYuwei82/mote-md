// macOS 更新下载的 NSURLSession 实现。由 updater.mm 在 Fenestra 分支内联，
// 保持原有一个编译单元，不新增 CMake 源文件。
#if defined(MOTE_FENESTRA_UPDATER)
// Fenestra 的系统 HTTP 目前只有 Windows 实现；macOS 在 Mote 内用 NSURLSession 补齐。
// get_stream 在 updater 的后台下载线程调用，不能用 main runloop 等待回调。
struct MacStreamState {
    const fns::updater::HttpChunkSink *sink = nullptr;
    std::stop_token stop;
    dispatch_semaphore_t done = nullptr;
    fns::updater::UpdateError error = fns::updater::UpdateError::None;
};

@interface MacStreamSessionDelegate : NSObject <NSURLSessionDataDelegate>
- (instancetype)initWithState:(MacStreamState *)state;
@end

@implementation MacStreamSessionDelegate {
    MacStreamState *_state;
}

- (instancetype)initWithState:(MacStreamState *)state
{
    self = [super init];
    if (self)
        _state = state;
    return self;
}

- (void)URLSession:(NSURLSession *)session
              dataTask:(NSURLSessionDataTask *)dataTask
    didReceiveResponse:(NSURLResponse *)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler
{
    const int status = static_cast<int>([(NSHTTPURLResponse *)response statusCode]);
    if (status == 200) {
        completionHandler(NSURLSessionResponseAllow);
    } else {
        _state->error = fns::updater::UpdateError::HttpStatus;
        completionHandler(NSURLSessionResponseCancel);
    }
}

- (void)URLSession:(NSURLSession *)session
         dataTask:(NSURLSessionDataTask *)dataTask
           didReceiveData:(NSData *)data
{
    if (_state->stop.stop_requested() || _state->error != fns::updater::UpdateError::None) {
        _state->error = fns::updater::UpdateError::Cancelled;
        [dataTask cancel];
        return;
    }
    const std::span<const std::byte> bytes(
        static_cast<const std::byte *>(data.bytes), data.length);
    if (!(*_state->sink)(bytes)) {
        _state->error = fns::updater::UpdateError::Cancelled;
        [dataTask cancel];
    }
}

- (void)URLSession:(NSURLSession *)session
                    task:(NSURLSessionTask *)task
    didCompleteWithError:(NSError *)nsError
{
    if (_state->error == fns::updater::UpdateError::None && nsError) {
        _state->error = nsError.code == NSURLErrorCancelled
            ? fns::updater::UpdateError::Cancelled
            : fns::updater::UpdateError::Network;
    }
    dispatch_semaphore_signal(_state->done);
}
@end

class MacHttpClient final : public fns::updater::HttpClient {
public:
    std::expected<fns::updater::HttpResponse, fns::updater::UpdateError> get(
        std::string_view url) override
    {
        __block fns::updater::HttpResponse response;
        __block fns::updater::UpdateError error = fns::updater::UpdateError::Network;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        NSURL *nsUrl = [NSURL URLWithString:
            [NSString stringWithUTF8String:std::string(url).c_str()]];
        if (!nsUrl)
            return std::unexpected(fns::updater::UpdateError::InvalidManifest);

        NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:nsUrl];
        request.timeoutInterval = kRequestTimeout;
        request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        NSURLSessionDataTask *task = [[NSURLSession sharedSession]
            dataTaskWithRequest:request
            completionHandler:^(NSData *data, NSURLResponse *urlResponse, NSError *nsError) {
                if (nsError) {
                    error = nsError.code == NSURLErrorCancelled
                        ? fns::updater::UpdateError::Cancelled
                        : fns::updater::UpdateError::Network;
                } else {
                    response.status = static_cast<int>(
                        [(NSHTTPURLResponse *)urlResponse statusCode]);
                    if (response.status == 200 && data) {
                        response.body.assign(static_cast<const char *>(data.bytes), data.length);
                        error = fns::updater::UpdateError::None;
                    } else {
                        error = fns::updater::UpdateError::HttpStatus;
                    }
                }
                dispatch_semaphore_signal(done);
            }];
        [task resume];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        if (error != fns::updater::UpdateError::None)
            return std::unexpected(error);
        return response;
    }

    std::expected<void, fns::updater::UpdateError> get_stream(
        std::string_view url, const fns::updater::HttpChunkSink &sink,
        std::stop_token stop) override
    {
        NSURL *nsUrl = [NSURL URLWithString:
            [NSString stringWithUTF8String:std::string(url).c_str()]];
        if (!nsUrl)
            return std::unexpected(fns::updater::UpdateError::InvalidManifest);
        if (stop.stop_requested())
            return std::unexpected(fns::updater::UpdateError::Cancelled);

        MacStreamState state;
        state.sink = &sink;
        state.stop = stop;
        state.done = dispatch_semaphore_create(0);
        NSURLSessionConfiguration *config =
            [NSURLSessionConfiguration defaultSessionConfiguration];
        config.timeoutIntervalForRequest = kRequestTimeout;
        MacStreamSessionDelegate *delegate =
            [[MacStreamSessionDelegate alloc] initWithState:&state];
        NSURLSession *session = [NSURLSession sessionWithConfiguration:config
                                                             delegate:delegate
                                                        delegateQueue:nil];
        NSURLSessionDataTask *task = [session dataTaskWithURL:nsUrl];
        std::stop_callback cancelOnStop(stop, [task] { [task cancel]; });
        [task resume];
        dispatch_semaphore_wait(state.done, DISPATCH_TIME_FOREVER);
        [session finishTasksAndInvalidate];
        if (state.error != fns::updater::UpdateError::None)
            return std::unexpected(state.error);
        return {};
    }
};
#endif
