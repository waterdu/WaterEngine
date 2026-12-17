package org.waterengine.project;

import android.opengl.Matrix;
import android.util.Log;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import com.google.android.filament.*;
import com.google.android.filament.gltfio.*;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.util.Arrays;

/** Platform presentation only: never supplies time, transforms, or audio to simulation. */
final class SceneRenderer implements SurfaceHolder.Callback, AutoCloseable {
    static {
        Filament.init();
        Gltfio.init();
    }
    interface Status { void surfaceReady(boolean ready); void surfaceGeometry(); void fatal(String message); }
    static final class Content {
        final ByteBuffer[] bytes;
        final int[] scale;
        final String[] clips;
        final int[] environment;
        final Cube sky,reflection;
        final String ambientAnimation;
        Content(String[] paths, int[] scale, String[] clips,int[] environment,String[] radiance,String ambientAnimation) throws IOException {
            if (environment.length!=49 || radiance.length!=2) throw new IOException("invalid environment packet");
            this.environment=environment;
            this.ambientAnimation=ambientAnimation;
            sky=Cube.read(radiance[0],false);
            reflection=Cube.read(radiance[1],true);
            if (paths.length != 0 && (paths.length != 3 || scale.length != 3 || clips.length != 10))
                throw new IOException("invalid Android scene attachment");
            this.scale = scale;
            this.clips = clips;
            bytes = new ByteBuffer[paths.length];
            for (int i=0; i<paths.length; ++i) {
                File file = new File(paths[i]);
                try (FileInputStream in = new FileInputStream(file)) {
                    long size = in.getChannel().size();
                    if (size < 16 || size > 100 * 1024 * 1024) throw new IOException("invalid GLB size: " + file.getName());
                    bytes[i] = in.getChannel().map(FileChannel.MapMode.READ_ONLY,0,size);
                }
                if (bytes[i].get(0)!='g' || bytes[i].get(1)!='l' || bytes[i].get(2)!='T' || bytes[i].get(3)!='F')
                    throw new IOException("expected GLB: " + file.getName());
            }
        }
    }
    static final class Cue {
        final int actor, fade;
        final String clip;
        Cue(int actor, String clip, int fade) { this.actor=actor;this.clip=clip;this.fade=fade; }
    }
    private final SurfaceHolder holder;
    private final Status status;
    private final Engine engine;
    private final Renderer renderer;
    private final Scene scene;
    private final View view;
    private final Camera camera;
    private final int cameraEntity;
    private final boolean low;
    private final int[] lights=new int[5];
    private int lightCount;
    private IndirectLight indirect;
    private Skybox skybox;
    private Texture skyTexture,reflectionTexture;
    private final UbershaderProvider materials;
    private final AssetLoader assets;
    private final ResourceLoader resources;
    private final Model[] models = new Model[3];
    private final float[] matrix = new float[16];
    private SwapChain swap;
    private Content current;
    private int width=1,height=1;
    private boolean closed;
    private long rendered,stageAnimationStart;
    private int stageAnimation=-1;
    private double touchZoom=1.0;
    private FrameRate meter;
    private Renderer.FrameInfo[] timing;
    private boolean frameRateEnabled;
    // Run only on the Activity thread. Times are not scheduler or simulation ticks.
    static final class FrameRate {
        private static final int CAP=121;
        private final long[] submitted=new long[CAP], values=new long[CAP],gaps=new long[CAP];
        private long start,lastPoll,lastLabel;
        private final long[][] observed={new long[CAP],new long[CAP]};
        private final int[] heads=new int[2],counts=new int[2];
        private final long[] newest=new long[2];
        private int head,count;
        String label="FPS --";
        void reset() {
            start=lastPoll=lastLabel=0;head=count=0;label="FPS --";
            Arrays.fill(heads,0);Arrays.fill(counts,0);Arrays.fill(newest,0);
        }
        void push(long ns) {
            if(start==0)start=ns;
            submitted[head]=ns;head=(head+1)%CAP;count=Math.min(CAP,count+1);
        }
        boolean due(long ns) {
            if(ns-lastPoll<100_000_000L)return false;
            lastPoll=ns;return true;
        }
        void report(long now,Renderer.FrameInfo[] available,int n) {
            long cutoff=Math.max(start,now-2_000_000_000L);
            for(int source=0;source<2;source++) {
                int got=0;
                for(int i=0;i<n;i++) {
                    Renderer.FrameInfo f=available[i];if(f==null)continue;
                    long t=source==0?f.displayPresent:f.gpuFrameComplete;
                    if(t>=cutoff && t>newest[source] && t<=now)values[got++]=t;
                }
                Arrays.sort(values,0,got);
                for(int i=0;i<got;i++)if(values[i]>newest[source]) {
                    newest[source]=values[i];
                    observed[source][heads[source]]=values[i];
                    heads[source]=(heads[source]+1)%CAP;
                    counts[source]=Math.min(CAP,counts[source]+1);
                }
            }
            if(now-lastLabel<500_000_000L)return;
            lastLabel=now;
            for(int source=0;source<3;source++) {
                int valid=0;
                long[] ring=source<2?observed[source]:submitted;
                int size=source<2?counts[source]:count;
                for(int i=0;i<size;i++)if(ring[i]>=cutoff)values[valid++]=ring[i];
                if(valid<9)continue;
                Arrays.sort(values,0,valid);
                // Don't let a stale count continue to mask a live submit estimate.
                if(now-values[valid-1]>500_000_000L)continue;
                int m=0;long sum=0;
                for(int i=1;i<valid;i++)if(values[i]>values[i-1]){
                    long gap=values[i]-values[i-1];gaps[m++]=gap;sum+=gap;
                }
                if(m<8 || sum<=0)continue;
                Arrays.sort(gaps,0,m);
                label=String.format(java.util.Locale.ROOT,"%s %.0f  P95 %.1f ms",
                    source==0?"FPS":source==1?"GPU FPS":"SUB FPS",m*1e9/sum,
                    gaps[(95*m+99)/100-1]/1e6);
                return;
            }
            label="FPS --";
        }
    }
    void setFrameRateEnabled(boolean on) {
        frameRateEnabled=on;
        if(on && meter==null) {
            meter=new FrameRate();
            timing=new Renderer.FrameInfo[Math.min(120,Math.max(0,renderer.getMaxFrameHistorySize()))];
            for(int i=0;i<timing.length;i++)timing[i]=new Renderer.FrameInfo();
        }
        resetFrameRate();
    }
    void resetFrameRate(){if(meter!=null)meter.reset();}
    void suspendFrameClock(){resetFrameRate();stageAnimationStart=0;}
    String frameRateLabel(){return meter==null?"FPS --":meter.label;}

    SceneRenderer(SurfaceView surface, Status status, boolean low) {
        this.low=low;
        this.holder=surface.getHolder();
        this.status=status;
        engine=Engine.create(Engine.Backend.OPENGL);
        renderer=engine.createRenderer();
        scene=engine.createScene();
        view=engine.createView();
        view.setScene(scene);
        view.setPostProcessingEnabled(false);
        cameraEntity=EntityManager.get().create();
        camera=engine.createCamera(cameraEntity);
        view.setCamera(camera);
        camera.lookAt(0,10,13,0,0,0,0,1,0);
        camera.setExposure(16f,1f/100f,100f);
        applyEnvironment(null);
        materials=new UbershaderProvider(engine);
        assets=new AssetLoader(engine,materials,EntityManager.get());
        resources=new ResourceLoader(engine);
        holder.addCallback(this);
    }

    @Override public void surfaceCreated(SurfaceHolder h) {
        if (closed) return;
        try {
            releaseSurface();
            swap=engine.createSwapChain(h.getSurface());
            status.surfaceReady(swap != null);
        } catch (RuntimeException ex) { status.fatal("Filament surface: "+ex.getMessage()); }
    }

    @Override public void surfaceChanged(SurfaceHolder h,int format,int w,int he) {
        width=Math.max(1,w);height=Math.max(1,he);
        if (!closed) {
            view.setViewport(new Viewport(0,0,width,height));
            status.surfaceGeometry();
        }
    }

    @Override public void surfaceDestroyed(SurfaceHolder h) { releaseSurface(); }

    private void releaseSurface() {
        resetFrameRate();
        stageAnimationStart=0;
        status.surfaceReady(false);
        if (swap != null) {
            engine.destroySwapChain(swap);
            engine.flushAndWait();
            swap=null;
        }
    }

    private static final class Model {
        FilamentAsset asset;
        Animator animator;
        final int[] clip=new int[5];
        int current=-1, previous=-1, start, previousStart, round, forced=-1, forceUntil;
        float fade=.065f;
        Model(FilamentAsset asset) { this.asset=asset; Arrays.fill(clip,-1); }
        int find(String name) {
            if (animator != null) for(int i=0;i<animator.getAnimationCount();++i)
                if(name.equals(animator.getAnimationName(i))) return i;
            return -1;
        }
        void select(int next,int tick,float fade) {
            if(next==current) return;
            previous=current;previousStart=start;current=next;start=tick;
            this.fade=fade;
        }
    }

    private void releaseModel(Model model) {
        if (model==null) return;
        scene.removeEntities(model.asset.getEntities());
        assets.destroyAsset(model.asset);
    }

    private Model load(ByteBuffer buffer,String[] names,int start) {
        final FilamentAsset asset=assets.createAsset(buffer.asReadOnlyBuffer());
        if(asset==null) throw new IllegalArgumentException("Filament rejected packaged GLB");
        try {
            for(String uri:asset.getResourceUris()) {
                if(uri!=null && !uri.startsWith("data:")) throw new IllegalArgumentException("external GLB URI not allowed");
            }
            if (asset.getRenderableEntities().length==0) throw new IllegalArgumentException("GLB has no renderable geometry");
            resources.loadResources(asset);
            asset.releaseSourceData();
            final Model m=new Model(asset);
            if (names!=null) {
                m.animator=asset.getInstance().getAnimator();
                for(int i=0;i<5;++i) {
                    m.clip[i]=m.find(names[start+i]);
                    if(m.clip[i]<0) throw new IllegalArgumentException("GLB is missing clip "+names[start+i]);
                }
            }
            return m;
        } catch (RuntimeException ex) {
            assets.destroyAsset(asset);
            throw ex;
        }
    }

    private void install(Content c) {
        if (current==c) return;
        final Model[] incoming=new Model[3];
        try {
            if(c!=null) for(int i=0;i<c.bytes.length;++i) incoming[i]=load(c.bytes[i],i==0?null:c.clips,(i-1)*5);
        } catch(RuntimeException ex) {
            for(Model m:incoming) if(m!=null) assets.destroyAsset(m.asset);
            throw ex;
        }
        for(int i=0;i<models.length;++i) {
            releaseModel(models[i]); models[i]=incoming[i];
            if(incoming[i]!=null) scene.addEntities(incoming[i].asset.getEntities());
        }
        applyEnvironment(c);
        stageAnimation=-1;stageAnimationStart=0;
        if(c!=null && models[0]!=null && !c.ambientAnimation.isEmpty()) {
            models[0].animator=models[0].asset.getInstance().getAnimator();
            stageAnimation=models[0].find(c.ambientAnimation);
            if(stageAnimation<0)
                throw new IllegalArgumentException("stage GLB missing ambient animation "+c.ambientAnimation);
        }
        current=c;
        if(models[0]!=null) transform(models[0],0,0,0,0,c.scale[0]/100f);
    }

    private static final class Cube {
        private static final byte[] KTX={(byte)0xab,0x4b,0x54,0x58,0x20,0x31,0x31,(byte)0xbb,13,10,26,10};
        final int face;
        final ByteBuffer[] mips;
        Cube(int face,ByteBuffer[] mips) { this.face=face;this.mips=mips; }
        static Cube read(String path,boolean reflection) throws IOException {
            if (path.isEmpty()) return null;
            try(FileInputStream in=new FileInputStream(path)) {
                long size=in.getChannel().size();
                if(size<64 || size>10*1024*1024) throw new IOException("bad HDR cube size");
                ByteBuffer b=in.getChannel().map(FileChannel.MapMode.READ_ONLY,0,size).order(ByteOrder.LITTLE_ENDIAN);
                for(byte x:KTX) if(b.get()!=x) throw new IOException("bad KTX1 magic");
                if(b.getInt()!=0x04030201 || b.getInt()!=0x8c3b || b.getInt()!=4 || b.getInt()!=0x1907 ||
                    b.getInt()!=0x8c3a || b.getInt()!=0x1907) throw new IOException("bad packed HDR cube");
                int face=b.getInt();
                if(face<4 || face>256 || (face&(face-1))!=0 || b.getInt()!=face || b.getInt()!=0 ||
                    b.getInt()!=0 || b.getInt()!=6) throw new IOException("bad HDR cube dimensions");
                int levels=b.getInt(),meta=b.getInt(),full=Integer.numberOfTrailingZeros(face)+1;
                if((levels!=full && (reflection || levels!=1)) || meta<0 || (meta&3)!=0 || meta>b.remaining())
                    throw new IOException("bad HDR cube levels");
                b.position(b.position()+meta);
                ByteBuffer[] mips=new ByteBuffer[levels];
                for(int n=0;n<levels;n++) {
                    int f=face>>n, bytes=f*f*4;
                    if(b.remaining()<4 || b.getInt()!=bytes || b.remaining()<bytes*6) throw new IOException("truncated HDR cube mip");
                    ByteBuffer m=b.slice().order(ByteOrder.LITTLE_ENDIAN);m.limit(bytes*6);
                    for(int offset=0;offset<m.limit();offset+=4) {
                        int packed=m.getInt(offset);
                        if((packed&0x7c0)==0x7c0 || ((packed>>>11)&0x7c0)==0x7c0 ||
                           ((packed>>>22)&0x3e0)==0x3e0) throw new IOException("non-finite HDR cube pixel");
                    }
                    mips[n]=m;
                    b.position(b.position()+bytes*6);
                }
                if(b.hasRemaining()) throw new IOException("trailing HDR cube bytes");
                return new Cube(face,mips);
            }
        }
        Texture upload(Engine engine,int cap) {
            int top=0,f=face;
            while(f>cap && top+1<mips.length){++top;f>>=1;}
            if(f>cap || !Texture.isTextureFormatSupported(engine,Texture.InternalFormat.R11F_G11F_B10F)) return null;
            Texture tex=new Texture.Builder().width(f).height(f).levels(mips.length-top)
                .sampler(Texture.Sampler.SAMPLER_CUBEMAP).format(Texture.InternalFormat.R11F_G11F_B10F).build(engine);
            try {
                for(int n=top;n<mips.length;n++) {
                    int w=face>>n;
                    tex.setImage(engine,n-top,0,0,0,w,w,6,new Texture.PixelBufferDescriptor(
                        mips[n].duplicate(),Texture.Format.RGB,Texture.Type.UINT_10F_11F_11F_REV));
                }
                return tex;
            } catch(RuntimeException ex) {
                engine.destroyTexture(tex);
                throw ex;
            }
        }
    }
    private static float linear(int ch) {
        float x=(ch&255)/255f;return x<=.04045f?x/12.92f:(float)Math.pow((x+.055f)/1.055f,2.4);
    }
    private static float[] rgb(int v){ return new float[]{linear(v>>16),linear(v>>8),linear(v)}; }
    private static byte srgb(float v) {
        float s=v<=.0031308f?v*12.92f:1.055f*(float)Math.pow(v,1.0/2.4)-.055f;
        return (byte)Math.round(Math.min(1,Math.max(0,s))*255);
    }
    private Texture gradient(int zenith,int horizon,int nadir) {
        final int edge=low?32:64;
        float[] z=rgb(zenith),h=rgb(horizon),n=rgb(nadir);
        ByteBuffer p=ByteBuffer.allocateDirect(edge*edge*6*4);
        for(int f=0;f<6;f++)for(int y=0;y<edge;y++)for(int x=0;x<edge;x++) {
            float u=(x+.5f)*2/edge-1,v=(y+.5f)*2/edge-1;
            float height=(f==2?1:f==3?-1:-v)/(float)Math.sqrt(1+u*u+v*v);
            float[] pole=height>=0?z:n;
            for(int k=0;k<3;k++)p.put(srgb(h[k]+Math.abs(height)*(pole[k]-h[k])));
            p.put((byte)255);
        }
        p.flip();
        Texture tex=new Texture.Builder().width(edge).height(edge).levels(1)
            .sampler(Texture.Sampler.SAMPLER_CUBEMAP).format(Texture.InternalFormat.SRGB8_A8).build(engine);
        try {
            tex.setImage(engine,0,0,0,0,edge,edge,6,new Texture.PixelBufferDescriptor(p,Texture.Format.RGBA,Texture.Type.UBYTE));
            return tex;
        } catch(RuntimeException ex){engine.destroyTexture(tex);throw ex;}
    }
    private void light(LightManager.Builder builder) {
        int id=EntityManager.get().create();
        try {
            builder.build(engine,id); lights[lightCount++]=id;scene.addEntity(id);
        } catch(RuntimeException ex){engine.destroyEntity(id);EntityManager.get().destroy(id);throw ex;}
    }
    private void clearEnvironment() {
        while(lightCount>0) {
            int id=lights[--lightCount];
            scene.remove(id);engine.destroyEntity(id);EntityManager.get().destroy(id);
        }
        if(indirect!=null){scene.setIndirectLight(null);engine.destroyIndirectLight(indirect);indirect=null;}
        if(skybox!=null){scene.setSkybox(null);engine.destroySkybox(skybox);skybox=null;}
        if(reflectionTexture!=null){engine.destroyTexture(reflectionTexture);reflectionTexture=null;}
        if(skyTexture!=null){engine.destroyTexture(skyTexture);skyTexture=null;}
    }
    private void applyEnvironment(Content content) {
        clearEnvironment();
        int[] e=content==null?null:content.environment;
        boolean configured=e!=null && e[0]!=0, pbr=configured && e[7]!=0;
        Renderer.ClearOptions clear=new Renderer.ClearOptions();
        clear.setClear(true);
        float[] bg=configured?rgb(e[3]):new float[]{.035f,.056f,.092f};
        clear.setClearColor(bg[0],bg[1],bg[2],1);
        renderer.setClearOptions(clear);
        View.FogOptions fog=new View.FogOptions();
        boolean useFog=configured && e[40]!=0;
        if(useFog) {
            fog.enabled=true;fog.color=rgb(e[43]);fog.distance=e[41]*.01f;fog.density=100f/(e[42]-e[41]);
            fog.heightFalloff=0;fog.cutOffDistance=1e8f;
        }
        view.setFogOptions(fog);
        // Keep baseline no-post-processing behavior unless a scene needs Filament fog or HDR tone mapping.
        view.setPostProcessingEnabled(useFog || (configured && content.sky!=null));
        camera.setExposure(16f,1f/100f,100f*(configured?(float)Math.pow(2,e[6]*.1):1f));
        int count=0,shadow=0;
        if(!configured) {
            light(new LightManager.Builder(LightManager.Type.DIRECTIONAL).color(1,.94f,.86f)
                .intensity(110000).direction(.42f,-.85f,-.38f).castShadows(false));
            return;
        }
        if(content.sky!=null)skyTexture=content.sky.upload(engine,low?Math.min(64,e[46]):e[46]);
        if(skyTexture==null && e[36]!=0)skyTexture=gradient(e[37],e[38],e[39]);
        if(skyTexture!=null) {
            skybox=new Skybox.Builder().environment(skyTexture).build(engine);scene.setSkybox(skybox);
        }
        if(!low && content.reflection!=null && e[47]>0 && e[48]>0)
            reflectionTexture=content.reflection.upload(engine,e[47]);
        int ambient=pbr?e[9]:0;
        if(ambient>0 || reflectionTexture!=null) {
            IndirectLight.Builder ibl=new IndirectLight.Builder();
            int intensity=reflectionTexture==null?ambient:e[48];
            float[] diffuse=rgb(e[2]);
            for(int i=0;i<3;i++)diffuse[i]*=ambient/(float)intensity;
            ibl.irradiance(1,diffuse).intensity(intensity);
            if(reflectionTexture!=null)ibl.reflections(reflectionTexture);
            indirect=ibl.build(engine);scene.setIndirectLight(indirect);
        }
        shadow=pbr&&!low?Math.min(e[10],e[45]):0;
        int key=pbr?e[8]:110000;
        if(key>0) {
            float[] c=rgb(e[1]);double y=Math.toRadians(e[4]), h=Math.toRadians(e[5]);
            LightManager.ShadowOptions opt=new LightManager.ShadowOptions();opt.shadowFar=42;
            if(shadow>0)opt.mapSize=shadow;
            light(new LightManager.Builder(LightManager.Type.DIRECTIONAL).color(c[0],c[1],c[2]).intensity(key)
                .direction((float)(-Math.sin(y)*Math.cos(h)),(float)-Math.sin(h),(float)(-Math.cos(y)*Math.cos(h)))
                .castShadows(shadow>0).shadowOptions(opt));
        }
        count=pbr&&!low?Math.min(e[11],e[44]):0;
        for(int i=0;i<count;i++) {
            int x=12+i*6;float[] c=rgb(e[x+5]);
            light(new LightManager.Builder(LightManager.Type.POINT).color(c[0],c[1],c[2])
                .position(e[x]*.01f,e[x+1]*.01f,e[x+2]*.01f).falloff(e[x+3]*.01f)
                .intensity(e[x+4]).castShadows(false));
        }
        if(shadow>0) {
            RenderableManager rm=engine.getRenderableManager();
            for(int i=0;i<models.length;i++) if(models[i]!=null)
                for(int ent:models[i].asset.getRenderableEntities()){
                    int inst=rm.getInstance(ent);
                    rm.setCastShadows(inst,true);rm.setReceiveShadows(inst,i==0);
                }
        }
        Log.i("WaterEngineProject","ANDROID_SCENE_ENV quality="+(low?"low":"balanced")+" pbr="+pbr+
              " points="+count+" shadow="+shadow+" sky="+(skyTexture!=null)+" reflection="+(reflectionTexture!=null));
    }

    private void transform(Model m,float x,float y,float z,float yaw,float size) {
        Matrix.setIdentityM(matrix,0);
        Matrix.translateM(matrix,0,x,y,z);
        Matrix.rotateM(matrix,0,yaw,0,1,0);
        Matrix.scaleM(matrix,0,size,size,size);
        TransformManager tm=engine.getTransformManager();
        tm.setTransform(tm.getInstance(m.asset.getRoot()),matrix);
    }

    private void actor(Model m,int i,int[] f,Cue[] cues) {
        final int tick=f[0], round=f[1];
        if (m.round!=round || tick<m.start) {
            m.round=round;m.current=-1;m.previous=-1;m.forced=-1;m.forceUntil=0;
        }
        final int pose=Math.max(0,Math.min(4,f[9+i]));
        float fade=.065f;
        final Cue cue=cues[i];
        if(cue!=null && pose!=4) {
            final int resolved=m.find(cue.clip);
            if(resolved>=0) {
                m.forced=resolved;
                m.forceUntil=tick+Math.max(1,(int)(60*m.animator.getAnimationDuration(resolved)));
                fade=cue.fade/1000f;
            }
        }
        if(tick>=m.forceUntil || pose==4) m.forced=-1;
        m.select(m.forced>=0?m.forced:m.clip[pose],tick,fade);
        final float duration=m.animator.getAnimationDuration(m.current);
        final float age=(tick-m.start)/60f;
        final boolean loop=m.current==m.clip[0] || m.current==m.clip[1];
        final float position=loop&&duration>0f?age%duration:Math.min(age,duration);
        m.animator.applyAnimation(m.current,position);
        if(m.previous>=0 && age<m.fade) {
            final float prevAge=Math.min((tick-m.previousStart)/60f,m.animator.getAnimationDuration(m.previous));
            m.animator.applyCrossFade(m.previous,prevAge,age/m.fade);
        }
        m.animator.updateBoneMatrices();
        final int me=3+i*2, foe=5-i*2;
        final float yaw=(float)Math.toDegrees(Math.atan2((double)f[foe]-f[me],(double)f[foe+1]-f[me+1]));
        transform(m,f[me]/6000f,.02f,f[me+1]/6000f,yaw,current.scale[i+1]/100f);
    }

    void pinchCamera(float from,float to) {
        if(!Float.isFinite(from)||!Float.isFinite(to)||from<4||to<4)return;
        final double n=Math.max(-3,Math.min(3,6*Math.log(to/from)/Math.log(2.0)));
        touchZoom=Math.max(.55,Math.min(2.25,touchZoom*Math.pow(2,-n/6)));
    }

    void draw(long time,Content c,int[] f,Cue[] cues) {
        if(closed || swap==null) return;
        try {
            if(c!=current)touchZoom=1.0;
            install(c);
            if(models[1]!=null) {
                actor(models[1],0,f,cues);actor(models[2],1,f,cues);
                final float cx=(f[3]+f[5])/12000f,cz=(f[4]+f[6])/12000f;
                final double distance=touchZoom*Math.max(4,Math.hypot((double)f[3]-f[5],(double)f[4]-f[6])/9000.0);
                camera.lookAt(cx,distance*1.7,cz+distance*1.45,cx,.75,cz,0,1,0);
                camera.setProjection(52,(double)width/height,.05,400);
            }
            if(renderer.beginFrame(swap,time)) {
                if(stageAnimation>=0) {
                    if(stageAnimationStart==0)stageAnimationStart=time;
                    Animator animator=models[0].animator;
                    float duration=animator.getAnimationDuration(stageAnimation);
                    if(duration>0) {
                        float age=(float)(Math.max(0,time-stageAnimationStart)*1e-9 % duration);
                        animator.applyAnimation(stageAnimation,age);
                        animator.updateBoneMatrices();
                    }
                }
                renderer.render(view);renderer.endFrame();
                if(frameRateEnabled) meter.push(System.nanoTime());
                if(++rendered==1) Log.i("WaterEngineProject","ANDROID_FILAMENT_FRAME_OK");
            }
            if(frameRateEnabled) {
                long now=System.nanoTime();
                if(meter.due(now)) {
                    int n=timing.length==0?0:renderer.getFrameInfoHistory(timing);
                    meter.report(now,timing,Math.max(0,Math.min(timing.length,n)));
                }
            }
        } catch (RuntimeException ex) {
            status.fatal("Filament draw: "+ex.getMessage());
        }
    }

    @Override public void close() {
        if(closed) return;
        holder.removeCallback(this);
        releaseSurface();
        closed=true;
        for(Model m:models) releaseModel(m);
        resources.destroy();
        assets.destroy();
        materials.destroyMaterials();
        materials.destroy();
        clearEnvironment();
        engine.destroyCameraComponent(cameraEntity); EntityManager.get().destroy(cameraEntity);
        engine.destroyView(view);engine.destroyScene(scene);engine.destroyRenderer(renderer);
        engine.destroy();
    }
}
