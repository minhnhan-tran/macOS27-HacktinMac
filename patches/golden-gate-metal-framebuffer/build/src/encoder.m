// Ordered encoder half of the AIR lowering ABI, shared by the driver and probes.
// Pipelines are selected by synthesized reflection, never client/function names.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <os/log.h>
#import <sys/sysctl.h>
#import <stdatomic.h>
#import "frontend.h"

typedef id (*FBNewPipeline)(id,SEL,id,NSUInteger,id *,NSError **) __attribute__((ns_returns_retained));
typedef id (*FBNewQueue)(id,SEL) __attribute__((ns_returns_retained));
typedef id (*FBNewQueueCount)(id,SEL,NSUInteger) __attribute__((ns_returns_retained));

static char pipelineKey, encoderKey, hooksKey, parallelKey, parallelHooksKey, deviceHooksKey, queueHooksKey, commandHooksKey;
@interface FBState : NSObject
@property MTLRenderPassDescriptor *pass;
@property NSArray<NSDictionary *> *bindings;
@property NSMutableDictionary<NSNumber *, id<MTLTexture>> *clientTextures;
@property NSMutableSet<NSNumber *> *overridden;
@property BOOL busy;
@property NSMutableArray *resources;
@property NSMutableDictionary *views;
@property MTLWinding winding;
@property NSInteger vertexDrawSlot;
@property NSInteger fragmentDrawSlot;
@property NSMutableDictionary *vertexBuffers;
@property NSMutableDictionary *fragmentBuffers;
@end
@implementation FBState
- (instancetype)init { if ((self = [super init])) {
    _clientTextures = [NSMutableDictionary new]; _overridden = [NSMutableSet new];
    _resources = [NSMutableArray new]; _views = [NSMutableDictionary new];
    _vertexDrawSlot=-1;_fragmentDrawSlot=-1;_vertexBuffers=[NSMutableDictionary new];_fragmentBuffers=[NSMutableDictionary new];
} return self; }
@end

static void fail(NSString *why) {
    @throw [NSException exceptionWithName:@"FramebufferEmulationUnsupported" reason:why userInfo:nil];
}
#if FB_SYSTEM
// The system build runs inside system programs (the icon service, WindowServer): nothing may throw out of a hook.
// Each problem is logged once and the original shader or draw is used instead.
static void note(id what) {
    NSString *line = [what isKindOfClass:NSException.class] ? [NSString stringWithFormat:@"%@: %@", [what name], [what reason]] : [what description];
    static NSMutableSet *seen; static dispatch_once_t once; dispatch_once(&once, ^{ seen = [NSMutableSet new]; });
    @synchronized(seen) { if (seen.count >= 64 || [seen containsObject:line]) return; [seen addObject:line]; }
    // NSLog's arguments show as <private> in the system log: log the text as public, and to stderr for the probes
    const char *text = line.UTF8String ?: "?";
    os_log(OS_LOG_DEFAULT, "metal-framebuffer: %{public}s", text);
    fprintf(stderr, "metal-framebuffer: %s\n", text);
}
#endif
static BOOL hook(Class c, SEL selector, id block) {
    Method method = class_getInstanceMethod(c, selector);
#if FB_SYSTEM
    if (!method) { note([NSString stringWithFormat:@"%s has no %@; left unhooked", class_getName(c), NSStringFromSelector(selector)]); return NO; }
#endif
    if (!method) fail(NSStringFromSelector(selector));
    class_replaceMethod(c, selector, imp_implementationWithBlock(block), method_getTypeEncoding(method));
    return YES;
}
static void record(id pipeline, MTLRenderPipelineReflection *reflection) {
    if (!pipeline) return;
    NSMutableArray *bindings = [NSMutableArray new];
    for (MTLArgument *arg in reflection.fragmentArguments) {
        if (!arg.active || arg.type != MTLArgumentTypeTexture || ![arg.name hasPrefix:@"__fbcompat_fb_attachment_"]) continue;
        NSString *number = [arg.name substringFromIndex:@"__fbcompat_fb_attachment_".length];
        NSScanner *scan = [NSScanner scannerWithString:number]; NSInteger attachment = -1;
        if (![scan scanInteger:&attachment] || !scan.atEnd || attachment < 0 || attachment > 7)
            fail(@"Invalid lowered attachment metadata");
        [bindings addObject:@{@"slot":@(arg.index), @"attachment":@(attachment), @"type":@(arg.textureType)}];
    }
    NSInteger vertex=-1,fragment=-1;
    for(MTLArgument *arg in reflection.vertexArguments)if(arg.active && arg.type==MTLArgumentTypeBuffer && [arg.name isEqual:@"__fbcompat_fb_draw"])vertex=arg.index;
    for(MTLArgument *arg in reflection.fragmentArguments)if(arg.active && arg.type==MTLArgumentTypeBuffer && [arg.name isEqual:@"__fbcompat_fb_draw"])fragment=arg.index;
    objc_setAssociatedObject(pipeline, &pipelineKey, @{@"bindings":bindings,@"vertex":@(vertex),@"fragment":@(fragment)}, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static NSUInteger width(MTLPrimitiveType type) {
    switch (type) {
        case MTLPrimitiveTypePoint: return 1;
        case MTLPrimitiveTypeLine: return 2;
        case MTLPrimitiveTypeTriangle: return 3;
        case MTLPrimitiveTypeLineStrip: return 2;
        case MTLPrimitiveTypeTriangleStrip: return 3;
        default: fail(@"Strip topology requires preserving winding and primitive identity"); return 0;
    }
}
static BOOL strip(MTLPrimitiveType type) {return type==MTLPrimitiveTypeLineStrip || type==MTLPrimitiveTypeTriangleStrip;}
static NSUInteger primitiveCount(MTLPrimitiveType type,NSUInteger count) {
    NSUInteger size=width(type);return strip(type)?(count<size?0:count-size+1):count/size;
}
static void prepare(id<MTLRenderCommandEncoder> encoder, FBState *state,NSInteger vertex,NSUInteger instance,NSUInteger primitive) {
    if (!state.pass) fail(@"Framebuffer pipeline has no tracked render pass");
    if (state.pass.renderTargetArrayLength > 1) fail(@"Layered framebuffer input requires layer-aware lowering");
#if FB_SYSTEM
    id<MTLTexture> first = nil; MTLLoadAction firstLoad = MTLLoadActionDontCare;
#endif
    for (NSDictionary *binding in state.bindings) {
        NSUInteger slot = [binding[@"slot"] unsignedIntegerValue];
        MTLRenderPassColorAttachmentDescriptor *attachment = state.pass.colorAttachments[[binding[@"attachment"] unsignedIntegerValue]];
        id<MTLTexture> texture = state.views[@(slot)] ?: attachment.texture;
        if (!texture) fail(@"Framebuffer input attachment is absent");
        if (attachment.depthPlane) fail(@"3D attachment depth-plane views require a separate lowering");
        if (!state.views[@(slot)] && (attachment.level || attachment.slice || texture.textureType == MTLTextureType2DArray || texture.textureType == MTLTextureTypeCube)) {
            texture = [texture newTextureViewWithPixelFormat:texture.pixelFormat
                textureType:(MTLTextureType)[binding[@"type"] unsignedIntegerValue]
                levels:NSMakeRange(attachment.level, 1) slices:NSMakeRange(attachment.slice, 1)];
            if (!texture) fail(@"Cannot make framebuffer subresource view");
        }
        if (texture.textureType != [binding[@"type"] unsignedIntegerValue]) fail(@"Framebuffer texture type differs from shader lowering");
        if (!state.views[@(slot)]) {state.views[@(slot)]=texture;[state.resources addObject:texture];}
#if FB_SYSTEM
        if (!(texture.usage & MTLTextureUsageShaderRead))
            note([NSString stringWithFormat:@"attachment %@ is not shader-readable (usage %lu, storage %lu): its reads may come back empty",
                  binding[@"attachment"], (unsigned long)texture.usage, (unsigned long)texture.storageMode]);
        if (!first) { first = texture; firstLoad = attachment.loadAction; }
#endif
        [encoder setFragmentTexture:texture atIndex:slot];
        [state.overridden addObject:@(slot)];
    }
    uint32_t draw[4]={(uint32_t)vertex,(uint32_t)instance,(uint32_t)primitive,0};
    if(state.vertexDrawSlot>=0)[encoder setVertexBytes:draw length:sizeof(draw) atIndex:state.vertexDrawSlot];
    if(state.fragmentDrawSlot>=0)[encoder setFragmentBytes:draw length:sizeof(draw) atIndex:state.fragmentDrawSlot];
    [encoder textureBarrier];
#if FB_SYSTEM
    static atomic_int shown;   // the first draws only: shows that the reads were redirected, and from what
    if (first && atomic_fetch_add(&shown, 1) < 3)
        note([NSString stringWithFormat:@"drew with framebuffer reads: %lu attachment(s); first %lux%lu, format %lu, %lu sample(s), usage %lu, storage %lu, load action %lu",
              (unsigned long)state.bindings.count, (unsigned long)first.width, (unsigned long)first.height, (unsigned long)first.pixelFormat,
              (unsigned long)first.sampleCount, (unsigned long)first.usage, (unsigned long)first.storageMode, (unsigned long)firstLoad]);
#endif
}
static NSMutableDictionary *bufferState(FBState *state,BOOL vertex) {return vertex?state.vertexBuffers:state.fragmentBuffers;}
static void restoreBuffer(id<MTLRenderCommandEncoder> e,FBState *state,BOOL vertex,NSInteger slot) {
    if(slot<0)return;NSDictionary *binding=bufferState(state,vertex)[@(slot)];
    if(binding[@"bytes"]) {
        NSData *data=binding[@"bytes"];
        if(vertex)[e setVertexBytes:data.bytes length:data.length atIndex:slot];else [e setFragmentBytes:data.bytes length:data.length atIndex:slot];
    } else {
        id buffer=binding[@"buffer"];if(buffer==NSNull.null)buffer=nil;NSUInteger offset=[binding[@"offset"] unsignedIntegerValue];
        if(vertex)[e setVertexBuffer:buffer offset:offset atIndex:slot];else [e setFragmentBuffer:buffer offset:offset atIndex:slot];
    }
}
static void bufferHooks(Class c,BOOL vertex) {
    NSString *stage=vertex?@"Vertex":@"Fragment";
    SEL s=NSSelectorFromString([NSString stringWithFormat:@"set%@Buffer:offset:atIndex:",stage]);IMP p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,id buffer,NSUInteger offset,NSUInteger index) {
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if(!state.busy)bufferState(state,vertex)[@(index)]=@{@"buffer":buffer?:NSNull.null,@"offset":@(offset)};
        ((void(*)(id,SEL,id,NSUInteger,NSUInteger))p)(e,s,buffer,offset,index);
    });
    s=NSSelectorFromString([NSString stringWithFormat:@"set%@Bytes:length:atIndex:",stage]);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,const void *bytes,NSUInteger length,NSUInteger index) {
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if(!state.busy)bufferState(state,vertex)[@(index)]=@{@"bytes":[NSData dataWithBytes:bytes length:length]};
        ((void(*)(id,SEL,const void *,NSUInteger,NSUInteger))p)(e,s,bytes,length,index);
    });
    s=NSSelectorFromString([NSString stringWithFormat:@"set%@Buffers:offsets:withRange:",stage]);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,const id<MTLBuffer> *buffers,const NSUInteger *offsets,NSRange range) {
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if(!state.busy)for(NSUInteger i=0;i<range.length;++i)bufferState(state,vertex)[@(range.location+i)]=@{@"buffer":(id)buffers[i]?:NSNull.null,@"offset":@(offsets[i])};
        ((void(*)(id,SEL,const id *,const NSUInteger *,NSRange))p)(e,s,buffers,offsets,range);
    });
    s=NSSelectorFromString([NSString stringWithFormat:@"set%@BufferOffset:atIndex:",stage]);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,NSUInteger offset,NSUInteger index) {
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if(!state.busy) {
            NSDictionary *old=bufferState(state,vertex)[@(index)];
            bufferState(state,vertex)[@(index)]=@{@"buffer":old[@"buffer"]?:NSNull.null,@"offset":@(offset)};
        }
        ((void(*)(id,SEL,NSUInteger,NSUInteger))p)(e,s,offset,index);
    });
}
static void encoderHooks(Class c) { @synchronized(FBState.class) {
    if (objc_getAssociatedObject(c, &hooksKey)) return;
    objc_setAssociatedObject(c, &hooksKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    bufferHooks(c,YES);bufferHooks(c,NO);
    SEL s = @selector(setFragmentTexture:atIndex:); IMP p = class_getMethodImplementation(c, s);
    hook(c,s,^(id e,id texture,NSUInteger index) {
        FBState *state = objc_getAssociatedObject(e,&encoderKey);
        if (!state.busy) { if (texture) state.clientTextures[@(index)] = texture; else [state.clientTextures removeObjectForKey:@(index)]; }
        ((void(*)(id,SEL,id,NSUInteger))p)(e,s,texture,index);
    });
    s=@selector(setFrontFacingWinding:);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,MTLWinding winding) {
        FBState *state=objc_getAssociatedObject(e,&encoderKey);if(!state.busy)state.winding=winding;
        ((void(*)(id,SEL,MTLWinding))p)(e,s,winding);
    });
    s = @selector(setFragmentTextures:withRange:); p = class_getMethodImplementation(c,s);
    hook(c,s,^(id e,const id<MTLTexture> *textures,NSRange range) {
        FBState *state = objc_getAssociatedObject(e,&encoderKey);
        if (!state.busy) for (NSUInteger i=0;i<range.length;++i) {
            if (textures[i]) state.clientTextures[@(range.location+i)] = textures[i];
            else [state.clientTextures removeObjectForKey:@(range.location+i)];
        }
        ((void(*)(id,SEL,const id *,NSRange))p)(e,s,textures,range);
    });
    s = @selector(setRenderPipelineState:); p = class_getMethodImplementation(c,s);
    hook(c,s,^(id<MTLRenderCommandEncoder> e,id ps) {
        FBState *state = objc_getAssociatedObject(e,&encoderKey);
        if(!state){((void(*)(id,SEL,id))p)(e,s,ps);return;}
        state.busy = YES;
        @try {
            for (NSNumber *slot in state.overridden) [e setFragmentTexture:state.clientTextures[slot] atIndex:slot.unsignedIntegerValue];
            restoreBuffer(e,state,YES,state.vertexDrawSlot);restoreBuffer(e,state,NO,state.fragmentDrawSlot);
        }
        @finally { state.busy = NO; }
        [state.overridden removeAllObjects]; [state.views removeAllObjects]; NSDictionary *info=objc_getAssociatedObject(ps,&pipelineKey);
        state.bindings=info[@"bindings"];state.vertexDrawSlot=info?[info[@"vertex"] integerValue]:-1;state.fragmentDrawSlot=info?[info[@"fragment"] integerValue]:-1;
        ((void(*)(id,SEL,id))p)(e,s,ps);
    });
    SEL direct = @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:);
    IMP directIMP = class_getMethodImplementation(c,direct);
    void (^drawDirect)(id,MTLPrimitiveType,NSUInteger,NSUInteger,NSUInteger,NSUInteger) =
        ^(id e,MTLPrimitiveType type,NSUInteger start,NSUInteger count,NSUInteger instances,NSUInteger base) {
        FBState *state = objc_getAssociatedObject(e,&encoderKey);
        if (!state.bindings.count || state.busy) {
            ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger,NSUInteger,NSUInteger))directIMP)(e,direct,type,start,count,instances,base); return;
        }
        state.busy = YES;
        @try {
            NSUInteger size = width(type);
            for (NSUInteger instance=0;instance<instances;++instance)
                for (NSUInteger primitive=0;primitive<primitiveCount(type,count);++primitive) {
                    prepare(e,state,start,base,primitive);
                    if(type==MTLPrimitiveTypeTriangleStrip)[e setFrontFacingWinding:state.winding^(primitive&1)];
                    ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger,NSUInteger,NSUInteger))directIMP)(e,direct,type,start+primitive*(strip(type)?1:size),size,1,base+instance);
                }
        }
#if FB_SYSTEM
        // The rewritten pipeline stays bound, so drawing again without its attachment textures would read
        // unbound resources: a draw that cannot be prepared is dropped (and logged) instead.
        @catch (id x) { note(x); }
#endif
        @finally { if(type==MTLPrimitiveTypeTriangleStrip)[e setFrontFacingWinding:state.winding];state.busy = NO; }
    };
    // the shorter draws go through drawDirect only when the full one exists (system build: a missing method is skipped)
    BOOL haveDirect = hook(c,direct,^(id e,NSUInteger a,NSUInteger b,NSUInteger n,NSUInteger i,NSUInteger base){drawDirect(e,a,b,n,i,base);});
    s=@selector(drawPrimitives:vertexStart:vertexCount:instanceCount:); p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,NSUInteger a,NSUInteger b,NSUInteger n,NSUInteger i){
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if (haveDirect && state.bindings.count && !state.busy) drawDirect(e,a,b,n,i,0);
        else ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger,NSUInteger))p)(e,s,a,b,n,i);
    });
    s=@selector(drawPrimitives:vertexStart:vertexCount:); p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,NSUInteger a,NSUInteger b,NSUInteger n){
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if (haveDirect && state.bindings.count && !state.busy) drawDirect(e,a,b,n,1,0);
        else ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger))p)(e,s,a,b,n);
    });
    SEL indexed=@selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:baseInstance:);
    IMP indexedIMP=class_getMethodImplementation(c,indexed);
    void (^drawIndexed)(id,MTLPrimitiveType,NSUInteger,MTLIndexType,id,NSUInteger,NSUInteger,NSInteger,NSUInteger)=
        ^(id e,MTLPrimitiveType type,NSUInteger count,MTLIndexType it,id buffer,NSUInteger offset,NSUInteger instances,NSInteger vertex,NSUInteger base) {
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if (!state.bindings.count || state.busy) {
            ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger,id,NSUInteger,NSUInteger,NSInteger,NSUInteger))indexedIMP)(e,indexed,type,count,it,buffer,offset,instances,vertex,base); return;
        }
        state.busy=YES;
        @try {
            NSUInteger size=width(type),stride=it==MTLIndexTypeUInt16?2:4;
            for(NSUInteger instance=0;instance<instances;++instance)
                for(NSUInteger primitive=0;primitive<primitiveCount(type,count);++primitive) {
                    prepare(e,state,vertex,base,primitive);
                    if(type==MTLPrimitiveTypeTriangleStrip)[e setFrontFacingWinding:state.winding^(primitive&1)];
                    ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger,id,NSUInteger,NSUInteger,NSInteger,NSUInteger))indexedIMP)(e,indexed,type,size,it,buffer,offset+primitive*(strip(type)?1:size)*stride,1,vertex,base+instance);
                }
        }
#if FB_SYSTEM
        // The rewritten pipeline stays bound, so drawing again without its attachment textures would read
        // unbound resources: a draw that cannot be prepared is dropped (and logged) instead.
        @catch (id x) { note(x); }
#endif
        @finally {if(type==MTLPrimitiveTypeTriangleStrip)[e setFrontFacingWinding:state.winding];state.busy=NO;}
    };
    BOOL haveIndexed = hook(c,indexed,^(id e,NSUInteger a,NSUInteger n,NSUInteger t,id b,NSUInteger o,NSUInteger i,NSInteger v,NSUInteger base){drawIndexed(e,a,n,t,b,o,i,v,base);});
    s=@selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,NSUInteger a,NSUInteger n,NSUInteger t,id b,NSUInteger o,NSUInteger i){
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if(haveIndexed && state.bindings.count && !state.busy)drawIndexed(e,a,n,t,b,o,i,0,0);
        else ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger,id,NSUInteger,NSUInteger))p)(e,s,a,n,t,b,o,i);
    });
    s=@selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,NSUInteger a,NSUInteger n,NSUInteger t,id b,NSUInteger o){
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
        if(haveIndexed && state.bindings.count && !state.busy)drawIndexed(e,a,n,t,b,o,1,0,0);
        else ((void(*)(id,SEL,NSUInteger,NSUInteger,NSUInteger,id,NSUInteger))p)(e,s,a,n,t,b,o);
    });
    // Do not silently execute a lowered shader with unbound attachments.
    s=@selector(drawPrimitives:indirectBuffer:indirectBufferOffset:);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,NSUInteger a,id b,NSUInteger o){
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
#if FB_SYSTEM
        if(state.bindings.count)note(@"Indirect draws need GPU-side primitive expansion; drawn unchanged");
#else
        if(state.bindings.count)fail(@"Indirect draws need GPU-side primitive expansion");
#endif
        ((void(*)(id,SEL,NSUInteger,id,NSUInteger))p)(e,s,a,b,o);
    });
    s=@selector(drawIndexedPrimitives:indexType:indexBuffer:indexBufferOffset:indirectBuffer:indirectBufferOffset:);p=class_getMethodImplementation(c,s);
    hook(c,s,^(id e,NSUInteger a,NSUInteger t,id b,NSUInteger o,id indirect,NSUInteger io){
        FBState *state=objc_getAssociatedObject(e,&encoderKey);
#if FB_SYSTEM
        if(state.bindings.count)note(@"Indirect indexed draws need GPU-side primitive expansion; drawn unchanged");
#else
        if(state.bindings.count)fail(@"Indirect indexed draws need GPU-side primitive expansion");
#endif
        ((void(*)(id,SEL,NSUInteger,NSUInteger,id,NSUInteger,id,NSUInteger))p)(e,s,a,t,b,o,indirect,io);
    });
}}

static FBState *trackEncoder(id e,MTLRenderPassDescriptor *desc) {
    if(!e)return nil;
    encoderHooks(object_getClass(e));FBState *state=[FBState new];state.pass=[desc copy];
    objc_setAssociatedObject(e,&encoderKey,state,OBJC_ASSOCIATION_RETAIN_NONATOMIC);return state;
}
static void parallelHooks(Class c) { @synchronized(FBState.class) {
    if(objc_getAssociatedObject(c,&parallelHooksKey))return;
    objc_setAssociatedObject(c,&parallelHooksKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    SEL selector=@selector(renderCommandEncoder);IMP original=class_getMethodImplementation(c,selector);
    hook(c,selector,^id(id parent) {
        id e=((id(*)(id,SEL))original)(parent,selector);if(!e)return nil;
        NSDictionary *context=objc_getAssociatedObject(parent,&parallelKey);
        FBState *state=trackEncoder(e,context[@"pass"]);NSMutableArray *lifetime=context[@"lifetime"];
        @synchronized(lifetime){[lifetime addObject:state];}return e;
    });
}}

static void commandHooks(Class c) { @synchronized(FBState.class) {
    if(!c || objc_getAssociatedObject(c,&commandHooksKey))return;
    objc_setAssociatedObject(c,&commandHooksKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    SEL s=@selector(renderCommandEncoderWithDescriptor:);IMP p=class_getMethodImplementation(c,s);
    hook(c,s,^id(id command,MTLRenderPassDescriptor *desc){
        id e=((id(*)(id,SEL,id))p)(command,s,desc);if(!e)return nil;
        FBState *state=trackEncoder(e,desc);
        // The command buffer can be unretained and the encoder can die before commit.
        // Keep generated views and pass attachments until the GPU has finished.
        [command addCompletedHandler:^(id<MTLCommandBuffer> finished){(void)finished;(void)state.resources;}];
        return e;
    });
    s=@selector(parallelRenderCommandEncoderWithDescriptor:);p=class_getMethodImplementation(c,s);
    hook(c,s,^id(id command,MTLRenderPassDescriptor *desc) {
        id parent=((id(*)(id,SEL,id))p)(command,s,desc);if(!parent)return nil;
        parallelHooks(object_getClass(parent));NSMutableArray *lifetime=[NSMutableArray new];
        objc_setAssociatedObject(parent,&parallelKey,@{@"pass":[desc copy],@"lifetime":lifetime},OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [command addCompletedHandler:^(id<MTLCommandBuffer> finished){(void)finished;(void)lifetime.count;}];return parent;
    });
}}

static void queueHooks(Class c) { @synchronized(FBState.class) {
    if(!c || objc_getAssociatedObject(c,&queueHooksKey))return;
    objc_setAssociatedObject(c,&queueHooksKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    for(NSString *name in @[@"commandBuffer",@"commandBufferWithUnretainedReferences"]) {
        SEL selector=NSSelectorFromString(name);IMP original=class_getMethodImplementation(c,selector);
        hook(c,selector,^id(id queue){id cb=((id(*)(id,SEL))original)(queue,selector);if(cb)commandHooks(object_getClass(cb));return cb;});
    }
    SEL selector=@selector(commandBufferWithDescriptor:);
    if(class_getInstanceMethod(c,selector)) {
        IMP original=class_getMethodImplementation(c,selector);
        hook(c,selector,^id(id queue,id desc){id cb=((id(*)(id,SEL,id))original)(queue,selector,desc);if(cb)commandHooks(object_getClass(cb));return cb;});
    }
}}
#if FB_SYSTEM
// A rewritten pipeline that the GPU's compiler cannot take must cost the program little, once: on the RX 580 the
// compiler service crashed on one, and when Metal restarted it, froze on it, which left the icon service (and every
// app waiting for icons) stuck for good. So it is compiled with a time limit, and the first failure or timeout turns
// rewrites off in this program and, through a marker file, in its later runs too: a marker written before a compile
// and removed after it also covers a program that is stopped while it waits. The failing pipeline's shaders are
// saved next to the marker, for a look at why the compiler fails on them. Removing the marker turns rewrites on again.
#define FB_REVISION "18"
static atomic_bool fbOff;
// The program's own user cache folder (a sandboxed program's is the one its sandbox lets it write to), else its
// temporary folder: the first of them a file can be made in.
static NSString *stateDir(void) {
    static NSString *dir; static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *forced = getenv("METAL_FRAMEBUFFER_STATE_DIR");   // tests
        NSMutableArray *candidates = [NSMutableArray new];
        if (forced) [candidates addObject:@(forced)];
        char path[PATH_MAX]; size_t n = confstr(_CS_DARWIN_USER_CACHE_DIR, path, sizeof path);
        if (n > 0 && n <= sizeof path) [candidates addObject:@(path)];
        n = confstr(_CS_DARWIN_USER_TEMP_DIR, path, sizeof path);
        if (n > 0 && n <= sizeof path) [candidates addObject:@(path)];
        for (NSString *c in candidates) {
            NSString *probe = [c stringByAppendingPathComponent:[NSString stringWithFormat:@".metal-framebuffer-%d", getpid()]];
            if ([NSData.data writeToFile:probe atomically:NO]) { unlink(probe.fileSystemRepresentation); dir = c; break; }
        }
        note(dir ? [NSString stringWithFormat:@"state folder: %@", dir] : @"no writable state folder: rewrites cannot stay off between runs");
    });
    return dir;
}
static NSString *statePath(NSString *name) { NSString *d = stateDir(); return d ? [d stringByAppendingPathComponent:name] : nil; }
static NSString *markerPath(void) { return statePath(@"metal-framebuffer-r" FB_REVISION ".off"); }
static double compileLimit(void) { const char *s = getenv("METAL_FRAMEBUFFER_TIMEOUT"); double v = s ? atof(s) : 0; return v > 0 ? v : 6; }
static BOOL rewritesOff(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *path = markerPath(); if (!path) return;
        NSString *why = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
        if (!why) return;
        atomic_store(&fbOff, true);
        note([NSString stringWithFormat:@"rewrites are off (%@): %@; original shaders used", markerPath(), why]);
    });
    return atomic_load(&fbOff);
}
static NSInteger compiling;   // under @synchronized(FBState.class)
// Also runs on the compile's own queue, where nothing catches an exception: no nil paths reach Foundation.
static void markCompiling(BOOL start) { @synchronized(FBState.class) {
    NSString *path = markerPath();
    if (start && compiling++ == 0 && path)
        [@"a rewritten pipeline was being compiled when the program stopped" writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
    if (!start && --compiling == 0 && !atomic_load(&fbOff) && path) [NSFileManager.defaultManager removeItemAtPath:path error:nil];
}}
static void saveShader(id<MTLFunction> function, NSString *kind) {
    NSData *data = FBFramebufferLibraryData(function); if (!data) return;
    NSString *path = statePath([NSString stringWithFormat:@"metal-framebuffer-r" FB_REVISION "-%@-%@.metallib", kind, function.name]);
    if (path && [data writeToFile:path atomically:YES]) note([NSString stringWithFormat:@"saved the %@ shader %@ to %@", kind, function.name, path]);
}
static void giveUp(NSString *why, MTLRenderPipelineDescriptor *lowered) {
    if (atomic_exchange(&fbOff, true)) return;
    @synchronized(FBState.class) {
        NSMutableString *text = [NSMutableString stringWithFormat:@"%@ (metal-framebuffer r" FB_REVISION ", %@, pid %d)\n", why, NSDate.date, getpid()];
        [text appendFormat:@"device %@; raster samples %lu; colour formats:", lowered.vertexFunction.device.name ?: lowered.fragmentFunction.device.name, (unsigned long)lowered.rasterSampleCount];
        for (NSUInteger i = 0; i < 8; i++) if (lowered.colorAttachments[i].pixelFormat) [text appendFormat:@" [%lu]=%lu", (unsigned long)i, (unsigned long)lowered.colorAttachments[i].pixelFormat];
        [text appendFormat:@"; depth %lu, stencil %lu\n", (unsigned long)lowered.depthAttachmentPixelFormat, (unsigned long)lowered.stencilAttachmentPixelFormat];
        NSError *e = nil;
        if (!markerPath() || ![text writeToFile:markerPath() atomically:YES encoding:NSUTF8StringEncoding error:&e])
            note([NSString stringWithFormat:@"cannot write the marker %@ (%@): later runs try again", markerPath(), e.localizedDescription]);
    }
    note([NSString stringWithFormat:@"%@; rewrites turned off in this program and its later runs (%@); original shaders used", why, markerPath()]);
    saveShader(lowered.fragmentFunction, @"fragment"); saveShader(lowered.vertexFunction, @"vertex");
}
// The compile runs on its own queue and may outlive the wait: everything it touches is its own.
static id compileRewritten(FBNewPipeline create, id device, SEL selector, MTLRenderPipelineDescriptor *lowered, NSUInteger flags,
                           MTLRenderPipelineReflection **reflection, NSError **error, BOOL *late) {
    NSMutableDictionary *box = [NSMutableDictionary new]; dispatch_semaphore_t done = dispatch_semaphore_create(0);
    const char *stall = getenv("METAL_FRAMEBUFFER_TEST_STALL"); double stallFor = stall ? atof(stall) : 0;   // tests: a compile that hangs
    markCompiling(YES);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        if (stallFor > 0) usleep((useconds_t)(stallFor * 1e6));
        MTLRenderPipelineReflection *r = nil; NSError *e = nil;
        id ps = create(device, selector, lowered, flags, &r, &e);
        @synchronized(box) { if (ps) box[@"ps"] = ps; if (r) box[@"r"] = r; if (e) box[@"e"] = e; }
        markCompiling(NO);
        dispatch_semaphore_signal(done);
    });
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(compileLimit() * NSEC_PER_SEC))) != 0) { *late = YES; return nil; }
    @synchronized(box) { *reflection = box[@"r"]; *error = box[@"e"]; return box[@"ps"]; }
}
#endif
static void deviceHooks(Class c) { @synchronized(FBState.class) {
    if(!c || objc_getAssociatedObject(c,&deviceHooksKey))return;
    objc_setAssociatedObject(c,&deviceHooksKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    SEL options=@selector(newRenderPipelineStateWithDescriptor:options:reflection:error:);
    IMP optionsIMP=class_getMethodImplementation(c,options);
#if FB_SYSTEM
    id (^create)(id,id,NSUInteger,id *,NSError **)=^id(id d,id desc,NSUInteger flags,id *reflection,NSError **error){
        @try {
            id original=[desc fragmentFunction];NSError *why=nil;
            if(rewritesOff())return ((FBNewPipeline)optionsIMP)(d,options,desc,flags,reflection,error);
            id fragment=original?FBFramebufferFunction(original,[desc rasterSampleCount],&why):nil;
            if(original && fragment!=original) {
                id vertex=[desc vertexFunction];id loweredVertex=nil;
                if(!fragment)note([NSString stringWithFormat:@"fragment rewrite failed (%@); original shader used",why.localizedDescription]);
                else if(vertex && !(loweredVertex=FBFramebufferVertexFunction(vertex,&why)))
                    note([NSString stringWithFormat:@"vertex rewrite failed (%@); original shaders used",why.localizedDescription]);
                else {
                    MTLRenderPipelineDescriptor *lowered=[desc copy];lowered.fragmentFunction=fragment;
                    if(vertex)lowered.vertexFunction=loweredVertex;
                    MTLRenderPipelineReflection *internal=nil;NSError *failed=nil;BOOL late=NO;
                    id ps=compileRewritten((FBNewPipeline)optionsIMP,d,options,lowered,flags|MTLPipelineOptionArgumentInfo,&internal,&failed,&late);
                    if(ps) {
                        record(ps,internal);if(reflection)*reflection=internal;
                        note(@"rewrote a pipeline that reads its colour attachments");
                        return ps;
                    }
                    giveUp(late?[NSString stringWithFormat:@"the rewritten pipeline was not compiled within %.0f seconds",compileLimit()]
                               :[NSString stringWithFormat:@"rewritten pipeline refused (%@)",failed.localizedDescription],lowered);
                }
            }
        } @catch (id x) { note(x); }
        return ((FBNewPipeline)optionsIMP)(d,options,desc,flags,reflection,error);
    };
#else
    id (^create)(id,id,NSUInteger,id *,NSError **)=^id(id d,id desc,NSUInteger flags,id *reflection,NSError **error){
        MTLRenderPipelineDescriptor *lowered=[desc copy];
        lowered.fragmentFunction=FBFramebufferFunction(lowered.fragmentFunction,lowered.rasterSampleCount,error);
        if([desc fragmentFunction] && !lowered.fragmentFunction)return nil;
        if(lowered.fragmentFunction!=[desc fragmentFunction]) {
            lowered.vertexFunction=FBFramebufferVertexFunction(lowered.vertexFunction,error);
            if([desc vertexFunction] && !lowered.vertexFunction)return nil;
        }
        MTLRenderPipelineReflection *internal=nil;
        id ps=((FBNewPipeline)optionsIMP)(d,options,lowered,flags|MTLPipelineOptionArgumentInfo,&internal,error);
        record(ps,internal);if(reflection)*reflection=internal;return ps;
    };
#endif
    hook(c,options,^id(id d,id desc,NSUInteger flags,id *reflection,NSError **error) __attribute__((ns_returns_retained)) {return create(d,desc,flags,reflection,error);});
    SEL s=@selector(newRenderPipelineStateWithDescriptor:error:);
    hook(c,s,^id(id d,id desc,NSError **error) __attribute__((ns_returns_retained)) {return create(d,desc,0,NULL,error);});
    s=@selector(newRenderPipelineStateWithDescriptor:completionHandler:);
    hook(c,s,^(id d,MTLRenderPipelineDescriptor *desc,void (^completion)(id,NSError *)) {
        MTLRenderPipelineDescriptor *copy=[desc copy];
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT,0),^{
            NSError *error=nil;id ps=create(d,copy,0,NULL,&error);completion(ps,error);
        });
    });
    s=@selector(newRenderPipelineStateWithDescriptor:options:completionHandler:);
    hook(c,s,^(id d,MTLRenderPipelineDescriptor *desc,NSUInteger flags,void (^completion)(id,id,NSError *)) {
        MTLRenderPipelineDescriptor *copy=[desc copy];
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT,0),^{
            NSError *error=nil;id reflection=nil;id ps=create(d,copy,flags,&reflection,&error);completion(ps,reflection,error);
        });
    });

    s=@selector(newCommandQueue);IMP p=class_getMethodImplementation(c,s);
    hook(c,s,^id(id device) __attribute__((ns_returns_retained)) {id queue=((FBNewQueue)p)(device,s);if(queue)queueHooks(object_getClass(queue));return queue;});
    s=@selector(newCommandQueueWithMaxCommandBufferCount:);p=class_getMethodImplementation(c,s);
    hook(c,s,^id(id device,NSUInteger count) __attribute__((ns_returns_retained)) {id queue=((FBNewQueueCount)p)(device,s,count);if(queue)queueHooks(object_getClass(queue));return queue;});
}}
#if FB_SYSTEM
static char descriptorHooksKey;
// A device whose class is not hooked yet: hook it, then hook its queue and command buffer classes through a
// throwaway queue, since the program may have made its queues before this point.
static void attachDevice(id<MTLDevice> device) {
    if (!device) return;
    for (Class k = object_getClass(device); k; k = class_getSuperclass(k))   // hooked already (Intel: as the driver loaded)
        if (objc_getAssociatedObject(k, &deviceHooksKey)) return;
    @try {
        deviceHooks(object_getClass(device));
        id<MTLCommandQueue> queue = [device newCommandQueue];
        (void)[queue commandBuffer];
        note([NSString stringWithFormat:@"hooked %s", object_getClassName(device)]);
    } @catch (id x) { note(x); }
}
// The GPU driver (AMD's on the PC) loads after this library, when the program first makes a device: hook each
// device when a shader is first attached to a render pipeline descriptor, before the pipeline is made.
static void descriptorHooks(Class c) { @synchronized(FBState.class) {
    if (!c || objc_getAssociatedObject(c, &descriptorHooksKey)) return;
    objc_setAssociatedObject(c, &descriptorHooksKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    SEL s = @selector(setFragmentFunction:); IMP p = class_getMethodImplementation(c, s);
    hook(c, s, ^(id desc, id<MTLFunction> function) {
        if (function) attachDevice(function.device);
        ((void(*)(id,SEL,id))p)(desc, s, function);
    });
}}
static char attachmentHooksKey, usageHooksKey, addedReadKey;
// A render pass gets its attachments before an encoder is made for it: hooking the device there also covers a
// program that encodes passes before it makes its first pipeline that reads its attachments.
static void attachmentHooks(Class c) { @synchronized(FBState.class) {
    if (!c || objc_getAssociatedObject(c, &attachmentHooksKey)) return;
    objc_setAssociatedObject(c, &attachmentHooksKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    SEL s = @selector(setTexture:); IMP p = class_getMethodImplementation(c, s);
    hook(c, s, ^(id attachment, id<MTLTexture> texture) {
        if (texture) attachDevice(texture.device);
        ((void(*)(id,SEL,id))p)(attachment, s, texture);
    });
}}
// The rewritten shaders read the attachments as textures, which needs ShaderRead usage (AMD's driver reads
// garbage or nothing without it); programs written for Apple GPUs, whose framebuffer fetch needs no usage, make
// render targets without it. Memoryless textures cannot have it.
// Memoryless storage is an Apple GPU feature: other GPUs (AMD's, Intel's) cannot make such textures at all, so
// without an Apple GPU they are made private instead (and can then be read as textures too). Apple GPUs exist only
// on Apple silicon, where this x86_64 library runs translated. METAL_FRAMEBUFFER_NO_MEMORYLESS=1 forces it (tests).
static BOOL noMemoryless(void) {
    static BOOL none; static dispatch_once_t once;
    dispatch_once(&once, ^{
        int translated = 0; size_t size = sizeof translated;
        if (sysctlbyname("sysctl.proc_translated", &translated, &size, NULL, 0) != 0) translated = 0;
        const char *force = getenv("METAL_FRAMEBUFFER_NO_MEMORYLESS");
        none = (force && *force == '1') || !translated;
    });
    return none;
}
static void usageHooks(Class c) { @synchronized(FBState.class) {
    if (!c || objc_getAssociatedObject(c, &usageHooksKey)) return;
    objc_setAssociatedObject(c, &usageHooksKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    SEL s = @selector(setUsage:); IMP p = class_getMethodImplementation(c, s);
    hook(c, s, ^(MTLTextureDescriptor *desc, MTLTextureUsage usage) {
        BOOL add = (usage & MTLTextureUsageRenderTarget) && !(usage & MTLTextureUsageShaderRead) && desc.storageMode != MTLStorageModeMemoryless;
        objc_setAssociatedObject(desc, &addedReadKey, add ? @YES : nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        if (add) { static dispatch_once_t once; dispatch_once(&once, ^{ note(@"render target textures are made shader-readable"); }); }
        ((void(*)(id,SEL,MTLTextureUsage))p)(desc, s, add ? usage | MTLTextureUsageShaderRead : usage);
    });
    SEL m = @selector(setStorageMode:); IMP q = class_getMethodImplementation(c, m);
    hook(c, m, ^(MTLTextureDescriptor *desc, MTLStorageMode mode) {
        if (mode == MTLStorageModeMemoryless && noMemoryless()) {
            static dispatch_once_t once; dispatch_once(&once, ^{ note(@"memoryless textures are made private: the GPU here cannot make them"); });
            mode = MTLStorageModePrivate;
        }
        ((void(*)(id,SEL,MTLStorageMode))q)(desc, m, mode);
        if (mode == MTLStorageModeMemoryless && objc_getAssociatedObject(desc, &addedReadKey)) {   // undo the addition
            objc_setAssociatedObject(desc, &addedReadKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            ((void(*)(id,SEL,MTLTextureUsage))p)(desc, s, desc.usage & ~MTLTextureUsageShaderRead);
        }
    });
    SEL o = @selector(setResourceOptions:); IMP r = class_getMethodImplementation(c, o);   // storage can come this way too
    hook(c, o, ^(MTLTextureDescriptor *desc, MTLResourceOptions options) {
        BOOL memoryless = (options & MTLResourceStorageModeMask) == MTLResourceStorageModeMemoryless;
        if (memoryless && noMemoryless()) { options = (options & ~MTLResourceStorageModeMask) | MTLResourceStorageModePrivate; memoryless = NO; }
        ((void(*)(id,SEL,MTLResourceOptions))r)(desc, o, options);
        if (memoryless && objc_getAssociatedObject(desc, &addedReadKey)) {
            objc_setAssociatedObject(desc, &addedReadKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            ((void(*)(id,SEL,MTLTextureUsage))p)(desc, s, desc.usage & ~MTLTextureUsageShaderRead);
        }
    });
}}
#endif
__attribute__((constructor)) static void install(void) { @autoreleasepool {
#if FB_SYSTEM
    // Loaded as a dependency of the legacy Intel driver, or by m27 into the programs /usr/lib/m27/native lists.
    // The Intel device class exists in the first case only; the descriptor hooks cover any driver loaded later.
    @try {
        Class intel = NSClassFromString(@"MTLIGAccelDevice");   // absent unless the Intel driver loaded this library
        if (intel) deviceHooks(intel);
        Class descriptor = objc_lookUpClass("MTLRenderPipelineDescriptor");
        if (!descriptor) { note(@"Metal is not loaded; nothing hooked"); return; }
        id probe = [descriptor new];
        descriptorHooks(object_getClass(probe)); descriptorHooks(object_getClass([probe copy]));
        MTLRenderPassDescriptor *pass = [objc_lookUpClass("MTLRenderPassDescriptor") new];
        id colour = pass.colorAttachments[0];
        attachmentHooks(object_getClass(colour)); attachmentHooks(object_getClass([colour copy]));
        id texture = [objc_lookUpClass("MTLTextureDescriptor") new];
        usageHooks(object_getClass(texture)); usageHooks(object_getClass([texture copy]));
    } @catch (id x) { note(x); }
#else
    if(!getenv("METAL_FRAMEBUFFER_PROBE"))return;
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();if(device)deviceHooks(object_getClass(device));
#endif
}}
