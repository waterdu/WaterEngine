package org.waterengine.project;

import android.app.Activity;
import android.graphics.Color;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.util.SparseIntArray;
import android.util.SparseBooleanArray;
import android.view.Choreographer;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicReference;
import org.json.JSONObject;

public final class PlayerActivity extends Activity implements SceneRenderer.Status {
    static { System.loadLibrary("waterengine_project"); }
    private native String nativePlay(String project,String saves,long ui);
    private static native long nativeCreateUi();
    private static native void nativeReleaseUi(long ui);
    private static native void nativeUiMetrics(long ui,long generation,int width,int height,int l,int t,int r,int b);
    private static native int nativeUiPointer(long ui,long generation,long revision,int id,int phase,float x,float y);
    private static native void nativeUiCancel(long ui,long generation);
    private static native boolean nativeUiKey(long ui,long generation,int key);
    private static native boolean nativeUiWheel(long ui,long generation,long revision,float x,float y,float dx,float dy);

    private static final class Frame {
        final int[] state;
        final String mode;
        final String[] hud, menu;
        final int selected;
        final boolean showHud;
        final SceneRenderer.Content content;
        final AuthoredUiView.Frame authored;
        Frame(int[] s,String mode,String[] hud,String[] menu,int selected,boolean showHud,
              SceneRenderer.Content c,AuthoredUiView.Frame authored){
            state=s;this.mode=mode;this.hud=hud;this.menu=menu;this.selected=selected;
            this.showHud=showHud;content=c;this.authored=authored;
        }
    }
    private final AtomicReference<Frame> latest=new AtomicReference<>();
    private final AtomicReference<SceneRenderer.Cue> cue1=new AtomicReference<>(),cue2=new AtomicReference<>();
    private final SceneRenderer.Cue[] cues=new SceneRenderer.Cue[2];
    private volatile boolean resumed,ready,closed;
    private volatile long uiToken;
    private long uiGeneration;
    private int uiWidth,uiHeight,leftInset,topInset,rightInset,bottomInset;
    private AuthoredUiView authoredView;
    private AuthoredUiView.Frame publishedUi,displayedUi; // worker and Activity ownership respectively
    private final SparseIntArray pointerOwners=new SparseIntArray();
    private final SparseBooleanArray authoredKeys=new SparseBooleanArray();
    private boolean routedGesture;
    private static final int OWNER_UI=1,OWNER_BATTLE=2,OWNER_DROP=3,OWNER_CAMERA=4;
    private TouchControls controls;
    private ProjectAudio audio;
    private SceneRenderer renderer;
    private FrameLayout layout;
    private LinearLayout panel;
    private TextView hud,fps;
    private SceneRenderer.Content pending;
    private String[] lastHud,lastMenu;
    private int lastSelected=-1;

    private final Choreographer.FrameCallback nextFrame=this::onFrame;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if(Build.VERSION.SDK_INT>=30)getWindow().setDecorFitsSystemWindows(false);
        else getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE|
            View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN|View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        uiToken=nativeCreateUi();
        layout=new InputLayout();
        layout.setBackgroundColor(Color.rgb(15,20,30));
        final SurfaceView surface=new SurfaceView(this);
        layout.addView(surface,new FrameLayout.LayoutParams(-1,-1));
        controls=new TouchControls(this);
        layout.addView(controls,new FrameLayout.LayoutParams(-1,-1));
        hud=text("Loading game…",17);
        hud.setPadding(dp(12),dp(7),dp(12),dp(7));
        final FrameLayout.LayoutParams hudParams=new FrameLayout.LayoutParams(-2,-2,Gravity.TOP|Gravity.START);
        layout.addView(hud,hudParams);
        panel=new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(18),dp(8),dp(18),dp(8));
        panel.setBackgroundColor(0xf4233248);
        panel.setVisibility(View.GONE);
        layout.addView(panel,new FrameLayout.LayoutParams(dp(360),-2,Gravity.TOP|Gravity.CENTER_HORIZONTAL));
        authoredView=new AuthoredUiView(this);
        layout.addView(authoredView,new FrameLayout.LayoutParams(-1,-1));
        fps=text("FPS --",12);
        fps.setVisibility(android.view.View.GONE);
        fps.setBackgroundColor(0xb0111824);
        fps.setPadding(dp(6),dp(2),dp(6),dp(2));
        fps.setClickable(false);fps.setFocusable(false);
        FrameLayout.LayoutParams fp=new FrameLayout.LayoutParams(-2,-2,Gravity.TOP|Gravity.RIGHT);
        fp.topMargin=dp(56);fp.rightMargin=dp(8);
        layout.addView(fps,fp);
        layout.setOnApplyWindowInsetsListener((v, ins)->{
            final int l,t,r,b;
            if(Build.VERSION.SDK_INT>=30){
                final android.graphics.Insets i=ins.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                l=i.left;t=i.top;r=i.right;b=i.bottom;
            }else{
                final android.view.DisplayCutout cut=Build.VERSION.SDK_INT>=28?ins.getDisplayCutout():null;
                l=Math.max(ins.getSystemWindowInsetLeft(),cut==null?0:cut.getSafeInsetLeft());
                t=Math.max(ins.getSystemWindowInsetTop(),cut==null?0:cut.getSafeInsetTop());
                r=Math.max(ins.getSystemWindowInsetRight(),cut==null?0:cut.getSafeInsetRight());
                b=Math.max(ins.getSystemWindowInsetBottom(),cut==null?0:cut.getSafeInsetBottom());
            }
            final boolean changed=l!=leftInset||t!=topInset||r!=rightInset||b!=bottomInset;
            leftInset=l;topInset=t;rightInset=r;bottomInset=b;
            controls.setInsets(l,t,r,b);
            final FrameLayout.LayoutParams hp=(FrameLayout.LayoutParams)hud.getLayoutParams();
            hp.leftMargin=l+dp(5);hp.topMargin=t+dp(2);hud.setLayoutParams(hp);
            final FrameLayout.LayoutParams mp=(FrameLayout.LayoutParams)panel.getLayoutParams();
            mp.topMargin=t+dp(6);mp.leftMargin=l;mp.rightMargin=r;mp.bottomMargin=b;
            panel.setLayoutParams(mp);
            final FrameLayout.LayoutParams fp2=(FrameLayout.LayoutParams)fps.getLayoutParams();
            fp2.rightMargin=r+dp(8);fp2.topMargin=t+dp(56);fps.setLayoutParams(fp2);
            if(changed)updateUiMetrics(true);
            return ins;
        });
        setContentView(layout);
        if(uiToken==0){fatal("Could not create Android UI session");return;}
        try{
            audio=new ProjectAudio(this);
            final String quality=getIntent().getStringExtra("waterengine_scene_quality");
            final android.app.ActivityManager manager=(android.app.ActivityManager)getSystemService(ACTIVITY_SERVICE);
            final boolean low="low".equals(quality) || (!"balanced".equals(quality) && manager!=null && manager.isLowRamDevice());
            renderer=new SceneRenderer(surface,this,low);
        }catch(RuntimeException|LinkageError ex){
            fatal("Android platform init: "+ex.getMessage());return;
        }
        new Thread(this::play,"waterengine-fixed-runner").start();
    }

    private void play(){
        String result;
        try{
            final File game=new File(getFilesDir(),"project");
            final File save=new File(getFilesDir(),"saves");
            MainActivity.install(getAssets(),"project",game);
            if(closed)return;
            result=nativePlay(game.getPath(),save.getPath(),uiToken);
        }catch(Exception|LinkageError ex){result="ANDROID_PROJECT_PLAYER_ERROR "+ex.getMessage();}
        if(result.startsWith("ANDROID_PROJECT_PLAYER_ERROR"))fatal(result);
    }
    @Override protected void onResume(){
        super.onResume();resumed=true;
        updateUiMetrics(true);
        if(audio!=null)audio.active(ready&&!closed);
        Choreographer.getInstance().postFrameCallback(nextFrame);
    }
    @Override protected void onPause(){
        resumed=false;
        if(renderer!=null)renderer.suspendFrameClock();
        updateUiMetrics(true);
        if(controls!=null)controls.reset();
        if(audio!=null)audio.active(false);
        Choreographer.getInstance().removeFrameCallback(nextFrame);
        super.onPause();
    }
    @Override protected void onDestroy(){
        closed=true;
        updateUiMetrics(true);
        final long release=uiToken;uiToken=0;
        if(release!=0)nativeReleaseUi(release);
        if(authoredView!=null){authoredView.content(null);authoredView.setAssets(new String[0],new String[0]);}
        Choreographer.getInstance().removeFrameCallback(nextFrame);
        if(renderer!=null)renderer.close();
        if(audio!=null)audio.close();
        super.onDestroy();
    }
    @Override public void surfaceReady(boolean online){
        ready=online;
        updateUiMetrics(true);
        if(!online&&controls!=null)controls.reset();
        if(audio!=null)audio.active(resumed&&ready&&!closed);
    }
    @Override public void surfaceGeometry(){updateUiMetrics(true);}
    @Override public void fatal(String message){
        Log.e("WaterEngineProject",message);
        closed=true;
        runOnUiThread(()->{
            if(isDestroyed())return;
            panel.setVisibility(View.GONE);
            if(authoredView!=null)authoredView.content(null);
            hud.setVisibility(View.VISIBLE);hud.setText(message);
            if(audio!=null)audio.active(false);
        });
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e){
        final int key=e.getKeyCode();
        if(e.getAction()==KeyEvent.ACTION_UP && authoredKeys.get(key)){
            authoredKeys.delete(key);return true;
        }
        if(e.getAction()==KeyEvent.ACTION_DOWN && authoredKeys.get(key))return true;
        final Frame f=latest.get();
        if(e.getAction()==KeyEvent.ACTION_DOWN && e.getRepeatCount()==0 && displayedUi!=null && f!=null &&
            !f.mode.equals("versus")&&!f.mode.equals("practice")&&!f.mode.equals("online")){
            final int nav=authoredKey(key,e.isShiftPressed());
            if(nav>=0 && nativeUiKey(uiToken,displayedUi.generation,nav)){
                authoredKeys.put(key,true);return true;
            }
        }
        if(controls!=null&&controls.key(e))return true;
        return super.dispatchKeyEvent(e);
    }
    private static int authoredKey(int key,boolean shift){
        switch(key){
            case KeyEvent.KEYCODE_DPAD_LEFT:case KeyEvent.KEYCODE_A:return 0;
            case KeyEvent.KEYCODE_DPAD_RIGHT:case KeyEvent.KEYCODE_D:return 1;
            case KeyEvent.KEYCODE_DPAD_UP:case KeyEvent.KEYCODE_W:return 2;
            case KeyEvent.KEYCODE_DPAD_DOWN:case KeyEvent.KEYCODE_S:return 3;
            case KeyEvent.KEYCODE_TAB:return shift?5:4;
            case KeyEvent.KEYCODE_DPAD_CENTER:case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_SPACE:case KeyEvent.KEYCODE_BUTTON_A:return 6;
            default:return -1;
        }
    }
    @Override public void onBackPressed(){
        final Frame f=latest.get();
        if(f==null || closed)finish();else controls.back();
    }

    // Called on the fixed native worker. UI, Filament and audio are only used on the Activity thread.
    @SuppressWarnings("unused")
    private long pollRunnerInput(){
        if(closed)return 1L<<63;
        if(!resumed||!ready)return 1L<<62;
        return controls.consume();
    }
    @SuppressWarnings("unused")
    private void configureProject(String layout,String[] ids,String[] files,String[] imageIds,String[] imageFiles,boolean frameRate) throws Exception{
        final JSONObject spec=TouchControls.readLayout(layout);
        runOnUiThread(()->{if(!closed){controls.setSpec(spec);audio.configure(ids,files);
            authoredView.setAssets(imageIds,imageFiles);
            final boolean on=getIntent().hasExtra("waterengine_frame_rate_overlay")
                ? getIntent().getBooleanExtra("waterengine_frame_rate_overlay",frameRate):frameRate;
            fps.setVisibility(on?android.view.View.VISIBLE:android.view.View.GONE);
            if(renderer!=null)renderer.setFrameRateEnabled(on);
        }});
    }
    @SuppressWarnings("unused")
    private void setSceneContent(String[] paths,int[] scales,String[] clips,String bgm,int[] environment,String[] radiance,String ambientAnimation) throws IOException{
        try{pending=new SceneRenderer.Content(paths,scales,clips,environment,radiance,ambientAnimation);}
        catch(IOException ex){fatal("Android content: "+ex.getMessage());throw ex;}
        cue1.set(null);cue2.set(null);
        runOnUiThread(()->{if(!closed)audio.bgm(bgm);});
    }
    @SuppressWarnings("unused")
    private void presentFrame(int[] state,String mode,String[] hud,String[] menu,int selected,boolean showHud,byte[] ui){
        if(ui!=null){
            try{
                final AuthoredUiView.Frame f=AuthoredUiView.Frame.parse(ui);
                if(publishedUi==null||publishedUi.generation!=f.generation||publishedUi.active!=f.active)
                    Log.i("WaterEngineProject","ANDROID_AUTHORED_UI generation="+f.generation+
                        " width="+f.width+" height="+f.height+" active="+f.active+" draws="+f.items.size());
                publishedUi=f;
            }catch(org.json.JSONException ex){
                Log.w("WaterEngineProject","ANDROID_AUTHORED_UI_PACKET_REJECTED",ex);
                publishedUi=null;
            }
        }
        latest.set(new Frame(state,mode,hud,menu,selected,showHud,pending,publishedUi));
    }
    @SuppressWarnings("unused")
    private void setProjectAudioMix(float bgm,float sfx,boolean muted){
        runOnUiThread(()->{if(!closed&&audio!=null)audio.mix(bgm,sfx,muted);});
    }
    @SuppressWarnings("unused")
    private void playProjectSound(String cue,float volume){
        runOnUiThread(()->{if(resumed&&ready&&!closed)audio.cue(cue,volume);});
    }
    @SuppressWarnings("unused")
    private void playProjectAnimation(int actor,String clip,int fade){
        if(actor==1)cue1.set(new SceneRenderer.Cue(actor,clip,fade));
        else if(actor==2)cue2.set(new SceneRenderer.Cue(actor,clip,fade));
    }
    private void onFrame(long time){
        if(!resumed || closed)return;
        final Frame f=latest.get();
        if(f!=null){
            controls.setMode(f.mode);
            final AuthoredUiView.Frame packet=f.authored;
            final boolean interest=packet!=null&&packet.active;
            displayedUi=interest&&packet.generation==uiGeneration&&packet.width==uiWidth&&packet.height==uiHeight
                ?packet:null;
            authoredView.content(displayedUi);
            final boolean hide=interest&&packet.hideLegacy;
            controls.setSuppressPads(hide&&!f.mode.equals("versus")&&!f.mode.equals("practice")&&!f.mode.equals("online"));
            display(f,hide);
            cues[0]=cue1.getAndSet(null);cues[1]=cue2.getAndSet(null);
            if(ready&&renderer!=null)renderer.draw(time,f.content,f.state,cues);
        }else if(ready&&renderer!=null){
            final int[] empty=new int[11];
            renderer.draw(time,null,empty,cues);
        }
        if(fps.getVisibility()==android.view.View.VISIBLE && renderer!=null) {
            final String label=renderer.frameRateLabel();
            if(!label.contentEquals(fps.getText()))fps.setText(label);
        }
        if(!closed)Choreographer.getInstance().postFrameCallback(nextFrame);
    }
    private void display(Frame f,boolean authoredHidesLegacy){
        if(authoredHidesLegacy){panel.setVisibility(View.GONE);hud.setVisibility(View.GONE);return;}
        final boolean hasMenu=f.menu.length>=4;
        panel.setVisibility(hasMenu?View.VISIBLE:View.GONE);
        hud.setVisibility(hasMenu&&!f.showHud?View.GONE:View.VISIBLE);
        if(!Arrays.equals(lastHud,f.hud)){
            lastHud=f.hud;
            final StringBuilder lines=new StringBuilder();
            for(String s:f.hud)if(!s.isEmpty()){
                if(lines.length()!=0)lines.append('\n');lines.append(s);
            }
            hud.setText(lines);
        }
        if(Arrays.equals(lastMenu,f.menu)&&lastSelected==f.selected)return;
        lastMenu=f.menu;lastSelected=f.selected;
        panel.removeAllViews();
        panel.setVisibility(hasMenu?View.VISIBLE:View.GONE);
        if(!hasMenu)return;
        panel.addView(text(f.menu[0],19),new LinearLayout.LayoutParams(-1,-2));
        if(!f.menu[1].isEmpty())panel.addView(text(f.menu[1],14),new LinearLayout.LayoutParams(-1,-2));
        for(int i=3;i<f.menu.length;++i){
            final int row=i-2;
            final TextView line=text((row==f.selected?"›  ":"   ")+f.menu[i],16);
            line.setPadding(dp(8),dp(4),dp(8),dp(4));
            line.setBackgroundColor(row==f.selected?0xea3f6da2:0x24304b62);
            line.setOnClickListener(v->controls.row(row));
            panel.addView(line,new LinearLayout.LayoutParams(-1,-2));
        }
        if(!f.menu[2].isEmpty())panel.addView(text(f.menu[2],13),new LinearLayout.LayoutParams(-1,-2));
    }
    private void updateUiMetrics(boolean force){
        if(layout==null||uiToken==0)return;
        final int w=resumed&&ready&&!closed?layout.getWidth():0;
        final int h=resumed&&ready&&!closed?layout.getHeight():0;
        if(!force&&w==uiWidth&&h==uiHeight)return;
        if(uiGeneration!=0)nativeUiCancel(uiToken,uiGeneration);
        pointerOwners.clear();
        if(controls!=null)controls.reset();
        displayedUi=null;
        if(authoredView!=null)authoredView.content(null);
        uiWidth=w;uiHeight=h;uiGeneration++;
        nativeUiMetrics(uiToken,uiGeneration,w,h,leftInset,topInset,rightInset,bottomInset);
    }

    private final class InputLayout extends FrameLayout {
        private float cameraSpan;
        InputLayout(){super(PlayerActivity.this);}
        private void pinch(MotionEvent event,boolean update,int skip){
            int first=-1,second=-1;
            for(int i=0;i<event.getPointerCount();++i){
                if(i==skip || pointerOwners.get(event.getPointerId(i),OWNER_DROP)!=OWNER_CAMERA)continue;
                if(first==-1)first=i;
                else if(second==-1)second=i;
                else {cameraSpan=0;return;}
            }
            final Frame f=latest.get();
            if(second<0 || f==null || !battle(f.mode)){cameraSpan=0;return;}
            final float span=(float)Math.hypot(event.getX(first)-event.getX(second),event.getY(first)-event.getY(second));
            if(update && cameraSpan>=4 && span>=4 && renderer!=null)renderer.pinchCamera(cameraSpan,span);
            cameraSpan=span;
        }
        private boolean battle(String mode){
            return mode.equals("versus")||mode.equals("practice")||mode.equals("online");
        }
        @Override protected void onSizeChanged(int w,int h,int ow,int oh){updateUiMetrics(false);}
        private boolean claim(int id,float x,float y,boolean first){
            final AuthoredUiView.Frame f=displayedUi;
            final Frame game=latest.get();
            if(f==null){
                pointerOwners.put(id,OWNER_DROP); // no input may target an older Surface packet
                return true;
            }
            final int result=nativeUiPointer(uiToken,f.generation,f.revision,id,0,x,y);
            if(result!=0){pointerOwners.put(id,result==1?OWNER_UI:OWNER_DROP);return true;}
            if(first && panel.getVisibility()==View.VISIBLE &&
                x>=panel.getLeft()&& x<panel.getRight()&&y>=panel.getTop()&&y<panel.getBottom()){
                return false; // an explicitly retained legacy panel owns this gesture
            }
            final boolean fight=game!=null&&battle(game.mode);
            if((fight||!f.hideLegacy)&&controls.pointerDown(id,x,y))pointerOwners.put(id,OWNER_BATTLE);
            else pointerOwners.put(id,fight?OWNER_CAMERA:OWNER_DROP);
            return true;
        }
        @Override public boolean dispatchTouchEvent(MotionEvent e){
            final int kind=e.getActionMasked();
            if(kind==MotionEvent.ACTION_DOWN){
                if(routedGesture&&uiToken!=0)nativeUiCancel(uiToken,uiGeneration);
                pointerOwners.clear();cameraSpan=0;
                final Frame current=latest.get();
                routedGesture=current!=null&&current.authored!=null&&current.authored.active;
                if(!routedGesture)return super.dispatchTouchEvent(e);
                final int i=e.getActionIndex();
                if(!claim(e.getPointerId(i),e.getX(i),e.getY(i),true)){
                    routedGesture=false;return super.dispatchTouchEvent(e);
                }
                return true;
            }
            if(!routedGesture)return super.dispatchTouchEvent(e);
            if(kind==MotionEvent.ACTION_POINTER_DOWN){
                final int i=e.getActionIndex();
                claim(e.getPointerId(i),e.getX(i),e.getY(i),false);
                pinch(e,false,-1);
            }else if(kind==MotionEvent.ACTION_MOVE){
                pinch(e,true,-1);
                for(int i=0;i<e.getPointerCount();i++){
                    final int id=e.getPointerId(i),own=pointerOwners.get(id,OWNER_DROP);
                    final float x=e.getX(i),y=e.getY(i);
                    if(own==OWNER_UI)nativeUiPointer(uiToken,uiGeneration,0,id,1,x,y);
                    else if(own==OWNER_BATTLE)controls.pointerMove(id,x,y);
                }
            }else if(kind==MotionEvent.ACTION_UP||kind==MotionEvent.ACTION_POINTER_UP){
                final int i=e.getActionIndex(),id=e.getPointerId(i),own=pointerOwners.get(id,OWNER_DROP);
                if(own==OWNER_UI)nativeUiPointer(uiToken,uiGeneration,0,id,2,e.getX(i),e.getY(i));
                else if(own==OWNER_BATTLE)controls.pointerUp(id);
                pointerOwners.delete(id);pinch(e,false,i);
                if(kind==MotionEvent.ACTION_UP){routedGesture=false;pointerOwners.clear();}
            }else if(kind==MotionEvent.ACTION_CANCEL){
                nativeUiCancel(uiToken,uiGeneration);
                controls.reset();
                routedGesture=false;
                pointerOwners.clear();cameraSpan=0;
            }
            return true;
        }
        @Override public boolean dispatchGenericMotionEvent(MotionEvent e){
            final AuthoredUiView.Frame f=displayedUi;
            if(f!=null&&e.getActionMasked()==MotionEvent.ACTION_SCROLL&&
                nativeUiWheel(uiToken,f.generation,f.revision,e.getX(),e.getY(),
                    e.getAxisValue(MotionEvent.AXIS_HSCROLL)*-48f,e.getAxisValue(MotionEvent.AXIS_VSCROLL)*-48f))
                return true;
            return super.dispatchGenericMotionEvent(e);
        }
    }

    private TextView text(String s,int size){
        final TextView t=new TextView(this);
        t.setText(s);t.setTextColor(0xfff2f7ff);t.setTextSize(size);
        t.setShadowLayer(3f,0,1,Color.BLACK);
        return t;
    }
    private int dp(int d){return Math.round(d*getResources().getDisplayMetrics().density);}
}
