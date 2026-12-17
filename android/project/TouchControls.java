package org.waterengine.project;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.util.SparseArray;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.io.File;
import java.io.FileInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONObject;

/** Touch/keyboard samples are latched between native fixed ticks, including quick taps. */
final class TouchControls extends View {
    private static final String TAGS="up down left right confirm back restart";
    private static final int[] UI={1,2,4,8,16,32,64};
    private static final class Pad {
        final String action;
        final int x,y,r;
        float cx,cy,cr;
        Pad(String a,int x,int y,int r) { action=a;this.x=x;this.y=y;this.r=r; }
    }
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Rect insets=new Rect();
    private final RectF area=new RectF();
    private final List<Pad> visible=new ArrayList<>();
    private final SparseArray<Pad> captured=new SparseArray<>();
    private JSONObject spec;
    private String mode="";
    private boolean suppressPads;
    private int dead=160,gutter=18;
    private int x,z,touchHeld,keysHeld,pressed,released,nav,row;
    private int navX,navZ;
    TouchControls(Context c) { super(c); setFocusableInTouchMode(true); }

    static JSONObject readLayout(String filename) throws Exception {
        if(filename==null || filename.isEmpty()) return null;
        final File file=new File(filename);
        if(file.length()<=0 || file.length()>64*1024) throw new IOException("invalid touch layout size");
        try(FileInputStream in=new FileInputStream(file); ByteArrayOutputStream out=new ByteArrayOutputStream()){
            final byte[] buf=new byte[4096];
            int n;while((n=in.read(buf))!=-1){out.write(buf,0,n);if(out.size()>64*1024) throw new IOException("touch layout exceeds 64 KiB");}
            final JSONObject root=new JSONObject(new String(out.toByteArray(),StandardCharsets.UTF_8));
            if(root.getInt("schema")!=1) throw new IOException("unsupported touch layout schema");
            root.getJSONObject("modes");root.getJSONObject("layouts");root.getJSONObject("groups");
            return root;
        }
    }

    synchronized void setSpec(JSONObject root) {
        spec=root;refresh();
    }
    synchronized void setInsets(int left,int top,int right,int bottom) {
        insets.set(left,top,right,bottom);place();
    }
    synchronized void setMode(String next) {
        if(!next.equals(mode)){mode=next;reset();refresh();}
    }
    synchronized void setSuppressPads(boolean value) {
        if(suppressPads!=value){suppressPads=value;reset();}
    }
    private static int limit(int n,int lo,int hi) { return Math.max(lo,Math.min(hi,n)); }
    private void refresh() {
        visible.clear();
        if(spec!=null) {
            final JSONObject modes=spec.optJSONObject("modes"), layouts=spec.optJSONObject("layouts"), groups=spec.optJSONObject("groups");
            final JSONArray masks=layouts.optJSONArray(modes.optString(mode,"navigation"));
            dead=limit(spec.optInt("dead_zone_permille",160),0,600);
            gutter=limit(spec.optInt("gutter_permille",18),0,100);
            if(masks!=null) for(int i=0;i<masks.length();++i){
                final JSONArray group=groups.optJSONArray(masks.optString(i));
                if(group==null) continue;
                for(int j=0;j<group.length()&&visible.size()<24;++j){
                    final JSONObject p=group.optJSONObject(j);
                    if(p!=null){
                        final String a=p.optString("action");
                        if(a.equals("move")||combatBit(a)!=0||uiBit(a)!=0)
                            visible.add(new Pad(a,limit(p.optInt("x"),0,1000),limit(p.optInt("y"),0,1000),
                                limit(p.optInt("radius"),25,200)));
                    }
                }
            }
        }
        if(visible.isEmpty()) {
            if(isFight()){
                visible.add(new Pad("move",170,750,145));
                visible.add(new Pad("a",905,795,74));visible.add(new Pad("b",778,870,66));
                visible.add(new Pad("c",778,660,66));visible.add(new Pad("dash",625,845,58));
                visible.add(new Pad("jump",930,620,60));
                if(!mode.equals("online"))visible.add(new Pad("back",925,165,52));
                if(mode.equals("practice"))visible.add(new Pad("restart",925,380,52));
            }else{
                visible.add(new Pad("up",170,650,57));visible.add(new Pad("down",170,895,57));
                visible.add(new Pad("left",77,775,57));visible.add(new Pad("right",263,775,57));
                visible.add(new Pad("confirm",875,825,72));visible.add(new Pad("back",730,825,61));
            }
        }
        place();
    }
    private boolean isFight(){return mode.equals("versus")||mode.equals("practice")||mode.equals("online");}
    private void place(){
        final float small=Math.max(1,Math.min(getWidth()-insets.left-insets.right,getHeight()-insets.top-insets.bottom));
        final float trim=small*gutter/1000f;
        area.set(insets.left+trim,insets.top+trim,getWidth()-insets.right-trim,getHeight()-insets.bottom-trim);
        for(Pad p:visible){
            p.cr=Math.max(3,small*p.r/1000f);
            p.cx=Math.max(area.left+p.cr,Math.min(area.right-p.cr,area.left+area.width()*p.x/1000f));
            p.cy=Math.max(area.top+p.cr,Math.min(area.bottom-p.cr,area.top+area.height()*p.y/1000f));
        }
        invalidate();
    }
    @Override protected synchronized void onSizeChanged(int w,int h,int oldw,int oldh){ place(); }
    @Override protected synchronized void onDraw(Canvas c){
        if(suppressPads)return;
        for(Pad p:visible){
            paint.setColor(captured.indexOfValue(p)>=0?0xc270b9f0:0x68406280);
            paint.setStyle(Paint.Style.FILL);c.drawCircle(p.cx,p.cy,p.cr,paint);
            paint.setColor(0xe8d9eaff);paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(2);
            c.drawCircle(p.cx,p.cy,p.cr,paint);
            paint.setStyle(Paint.Style.FILL);paint.setTextSize(Math.min(p.cr*.55f,36));
            paint.setTextAlign(Paint.Align.CENTER);
            c.drawText(label(p.action),p.cx,p.cy-(paint.ascent()+paint.descent())*.5f,paint);
        }
    }
    private static String label(String a){
        switch(a){
            case "confirm":return "✓";case "back":return "↩";case "restart":return "↻";
            case "up":return "▲";case "down":return "▼";case "left":return "◀";case "right":return "▶";
            case "move":return "⊕";case "dash":return "»";default:return a.toUpperCase(java.util.Locale.ROOT);
        }
    }
    private static int combatBit(String a){
        switch(a){case "a":return 1;case "b":return 2;case "c":return 4;case "dash":return 8;case "jump":return 16;default:return 0;}
    }
    private static int uiBit(String a){
        String[] names=TAGS.split(" ");
        for(int i=0;i<names.length;++i) if(a.equals(names[i])) return UI[i];
        return 0;
    }
    private Pad at(float tx,float ty){
        Pad best=null;float score=Float.MAX_VALUE;
        for(Pad p:visible){
            float dx=tx-p.cx,dy=ty-p.cy,d=(dx*dx+dy*dy)/(p.cr*p.cr);
            if(d<=1&&d<score){best=p;score=d;}
        }
        return best;
    }
    private void stick(Pad p,float tx,float ty){
        double dx=tx-p.cx,dy=ty-p.cy,dist=Math.hypot(dx,dy),start=p.cr*dead/1000.0;
        if(dist<=start){x=z=0;return;}
        final double m=Math.min(1,(dist-start)/(p.cr-start))*127/dist;
        x=(int)Math.round(dx*m);z=(int)Math.round(dy*m);
    }
    private void updateHeld(int prior){
        final int held=touchHeld|keysHeld;
        pressed|=held&~prior;released|=prior&~held;
    }
    private void refreshTouchButtons(){
        final int before=touchHeld|keysHeld;
        touchHeld=0;
        for(int i=0;i<captured.size();++i)touchHeld|=combatBit(captured.valueAt(i).action);
        updateHeld(before);
    }
    synchronized boolean pointerDown(int pid,float tx,float ty){
        if(suppressPads)return false;
        final Pad p=at(tx,ty);
        if(p==null)return false;
        if(p.action.equals("move")&&captured.indexOfValue(p)>=0)return false;
        captured.put(pid,p);
        nav|=uiBit(p.action);
        if(p.action.equals("move"))stick(p,tx,ty);
        refreshTouchButtons();
        invalidate();
        return true;
    }
    synchronized void pointerMove(int pid,float tx,float ty){
        final Pad p=captured.get(pid);
        if(p!=null&&p.action.equals("move"))stick(p,tx,ty);
        invalidate();
    }
    synchronized void pointerUp(int pid){
        final Pad p=captured.get(pid);
        if(p!=null&&p.action.equals("move"))x=z=0;
        captured.remove(pid);refreshTouchButtons();
        invalidate();
    }
    @Override public synchronized boolean onTouchEvent(MotionEvent e){
        final int kind=e.getActionMasked(),i=e.getActionIndex(),pid=e.getPointerId(i);
        if(kind==MotionEvent.ACTION_DOWN||kind==MotionEvent.ACTION_POINTER_DOWN){
            final Pad p=at(e.getX(i),e.getY(i));
            if(p==null && kind==MotionEvent.ACTION_DOWN)return false;
            if(p!=null) {
                if(p.action.equals("move")&&captured.indexOfValue(p)>=0)return true;
                captured.put(pid,p);
                nav|=uiBit(p.action);
                if(p.action.equals("move"))stick(p,e.getX(i),e.getY(i));
            }
            refreshTouchButtons();
        }else if(kind==MotionEvent.ACTION_MOVE){
            for(int j=0;j<e.getPointerCount();++j){
                Pad p=captured.get(e.getPointerId(j));
                if(p!=null&&p.action.equals("move"))stick(p,e.getX(j),e.getY(j));
            }
        }else if(kind==MotionEvent.ACTION_POINTER_UP||kind==MotionEvent.ACTION_UP){
            final Pad p=captured.get(pid);
            if(p!=null&&p.action.equals("move"))x=z=0;
            captured.remove(pid);refreshTouchButtons();
            if(kind==MotionEvent.ACTION_UP)performClick();
        }else if(kind==MotionEvent.ACTION_CANCEL){ reset(); }
        invalidate();return true;
    }
    @Override public boolean performClick(){super.performClick();return true;}
    synchronized void row(int oneBased){ row=limit(oneBased,1,8); }
    synchronized void back(){ nav|=32; }
    synchronized void reset(){
        captured.clear();
        x=z=navX=navZ=touchHeld=keysHeld=pressed=released=nav=row=0;
        invalidate();
    }
    synchronized long consume(){
        final int sx=navX==0?x:navX,sz=navZ==0?z:navZ;
        long value=(sx&255L)|((sz&255L)<<8)|(((touchHeld|keysHeld)&511L)<<16)|
            ((pressed&511L)<<25)|((released&511L)<<34)|((nav&127L)<<43)|((row&15L)<<50);
        pressed=released=nav=row=0;
        return value;
    }
    synchronized boolean key(KeyEvent event){
        boolean down=event.getAction()==KeyEvent.ACTION_DOWN;
        int key=event.getKeyCode(), b=0, u=0;
        if(isFight()){
            switch(key){
                case KeyEvent.KEYCODE_BUTTON_A:case KeyEvent.KEYCODE_J:b=1;break;
                case KeyEvent.KEYCODE_BUTTON_B:case KeyEvent.KEYCODE_K:b=2;break;
                case KeyEvent.KEYCODE_BUTTON_X:case KeyEvent.KEYCODE_L:b=4;break;
                case KeyEvent.KEYCODE_BUTTON_Y:case KeyEvent.KEYCODE_SHIFT_LEFT:b=8;break;
                case KeyEvent.KEYCODE_DPAD_LEFT:case KeyEvent.KEYCODE_A:navX=down?-127:(navX<0?0:navX);return true;
                case KeyEvent.KEYCODE_DPAD_RIGHT:case KeyEvent.KEYCODE_D:navX=down?127:(navX>0?0:navX);return true;
                case KeyEvent.KEYCODE_DPAD_UP:case KeyEvent.KEYCODE_W:navZ=down?-127:(navZ<0?0:navZ);return true;
                case KeyEvent.KEYCODE_DPAD_DOWN:case KeyEvent.KEYCODE_S:navZ=down?127:(navZ>0?0:navZ);return true;
                case KeyEvent.KEYCODE_ESCAPE:case KeyEvent.KEYCODE_BUTTON_START:u=32;break;
                case KeyEvent.KEYCODE_R:u=64;break;
            }
        }else{
            switch(key){
                case KeyEvent.KEYCODE_DPAD_UP:case KeyEvent.KEYCODE_W:u=1;break;
                case KeyEvent.KEYCODE_DPAD_DOWN:case KeyEvent.KEYCODE_S:u=2;break;
                case KeyEvent.KEYCODE_DPAD_LEFT:case KeyEvent.KEYCODE_A:u=4;break;
                case KeyEvent.KEYCODE_DPAD_RIGHT:case KeyEvent.KEYCODE_D:u=8;break;
                case KeyEvent.KEYCODE_ENTER:case KeyEvent.KEYCODE_SPACE:case KeyEvent.KEYCODE_BUTTON_A:u=16;break;
                case KeyEvent.KEYCODE_ESCAPE:case KeyEvent.KEYCODE_BUTTON_B:u=32;break;
                case KeyEvent.KEYCODE_R:u=64;break;
            }
        }
        if(b!=0){int before=touchHeld|keysHeld;if(down)keysHeld|=b;else keysHeld&=~b;updateHeld(before);}
        if(u!=0&&down&&event.getRepeatCount()==0)nav|=u;
        return b!=0||u!=0;
    }
}
