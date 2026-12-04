// Metal device acquisition across the guest/native boundary (issue #15): a translated process, as the Dock and
// DockHelper are, must get the same Metal device the native process gets from MTLCreateSystemDefaultDevice and
// MTLCopyAllDevices, and RenderBox (the private framework the Dock's menu glass draws with) must find it too.
// Prints one line per check; the device name and count must match the native arm64 run.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <dlfcn.h>
#include <objc/message.h>
#include <objc/runtime.h>

int main(void) {
    @autoreleasepool {
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        printf("default %s\n", d ? d.name.UTF8String : "(nil)");
        NSArray<id<MTLDevice>> *all = MTLCopyAllDevices();
        printf("all %lu\n", (unsigned long)all.count);
        for (id<MTLDevice> x in all) printf("  %s\n", x.name.UTF8String);
        if (!d) return 1;
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Unorm
                                                                                      width:128 height:128 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        id<MTLTexture> t = [d newTextureWithDescriptor:td];
        printf("texture %s\n", t ? "ok" : "(nil)");
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLCommandBuffer> cb = [q commandBuffer];
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = t;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0.25, 0.5, 0.75, 1);
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        [[cb renderCommandEncoderWithDescriptor:rp] endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        printf("commandbuffer %s\n", cb.status == MTLCommandBufferStatusCompleted ? "completed" : "failed");
        if (!dlopen("/System/Library/PrivateFrameworks/RenderBox.framework/RenderBox", RTLD_NOW)) {
            printf("renderbox (absent)\n");
            return t && cb.status == MTLCommandBufferStatusCompleted ? 0 : 1;
        }
        Class rb = objc_getClass("RBDevice");
        BOOL sup = rb && ((BOOL(*)(id, SEL))objc_msgSend)(rb, sel_registerName("isSupported"));
        id rd = rb ? ((id(*)(id, SEL))objc_msgSend)(rb, sel_registerName("sharedDefaultDevice")) : nil;
        printf("renderbox supported=%d device=%s\n", sup, rd ? object_getClassName(rd) : "(nil)");
        return t && cb.status == MTLCommandBufferStatusCompleted && rd ? 0 : 1;
    }
}
