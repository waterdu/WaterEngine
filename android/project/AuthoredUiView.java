package org.waterengine.project;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.util.Log;
import android.view.View;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Rasterizes the engine's resolved boxes and clips; never calculates hit regions. */
final class AuthoredUiView extends View {
    private static final int RECT=0,TEXT=1,IMAGE=2,BUTTON=3,PROGRESS=4;
    private static final int MAX_ASSETS=64,MAX_IMAGES=24,MAX_EDGE=2048;
    private static final long MAX_FILE=8L*1024*1024,MAX_DECODED=32L*1024*1024;
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
    private final TextPaint letters=new TextPaint(Paint.ANTI_ALIAS_FLAG|Paint.SUBPIXEL_TEXT_FLAG);
    private final Path path=new Path();
    private final LinkedHashMap<String,Bitmap> images=new LinkedHashMap<>(24,.75f,true);
    private final Map<String,String> paths=new HashMap<>();
    private final HashSet<String> failed=new HashSet<>();
    private final HashSet<String> reported=new HashSet<>();
    private Frame frame;
    private long decodedBytes;

    static final class Frame {
        final long generation,revision;
        final int width,height;
        final float scale;
        final boolean active,hideLegacy;
        final Locale locale;
        final ArrayList<Item> items;
        Frame(JSONObject json) throws JSONException {
            if(json.getInt("version")!=1)throw new JSONException("Unsupported Android UI packet");
            generation=json.getLong("generation");revision=json.getLong("revision");
            width=json.getInt("width");height=json.getInt("height");
            scale=(float)json.getDouble("scale");
            active=json.optBoolean("active");hideLegacy=json.optBoolean("hideLegacy",true);
            final String tag=json.optString("locale","");
            locale=tag.isEmpty()?Locale.getDefault():Locale.forLanguageTag(tag);
            final JSONArray a=json.getJSONArray("items");
            if(a.length()>128 || width<0 || height<0 || !Float.isFinite(scale))
                throw new JSONException("Android UI data exceeds supported bounds");
            items=new ArrayList<>(a.length());
            for(int i=0;i<a.length();i++)items.add(new Item(a.getJSONObject(i)));
        }
        static Frame parse(byte[] data) throws JSONException {
            if(data.length>768*1024)throw new JSONException("Android UI packet too large");
            return new Frame(new JSONObject(new String(data,StandardCharsets.UTF_8)));
        }
    }
    private static final class Item {
        final RectF box,clip;
        final int kind,color,align,overflow,fit;
        final Integer to,stroke,hover,press,focus,disabledColor,fillTo;
        final float size,radius,value;
        final boolean hovered,pressed,focused,disabled,bold,reverse;
        final String text,asset,font;
        final float[] crop;
        Item(JSONObject v) throws JSONException {
            box=rect(v.getJSONArray("box"));
            clip=rect(v.getJSONArray("clip"));
            kind=v.getInt("kind");color=argb(v.getLong("color"));
            to=optColor(v,"to");stroke=optColor(v,"stroke");hover=optColor(v,"hover");
            press=optColor(v,"press");focus=optColor(v,"focus");
            disabledColor=optColor(v,"disabledColor");fillTo=optColor(v,"fillTo");
            align=v.optInt("align");overflow=v.optInt("overflow");fit=v.optInt("fit");
            size=(float)v.optDouble("size");radius=(float)v.optDouble("radius",0);
            value=(float)v.optDouble("value",0);
            hovered=v.optBoolean("hovered");pressed=v.optBoolean("pressed");
            focused=v.optBoolean("focused");disabled=v.optBoolean("disabled");
            bold=v.optBoolean("bold",true);reverse=v.optBoolean("reverse");
            text=v.optString("text","");asset=v.optString("asset","");font=v.optString("font","system");
            final JSONArray c=v.optJSONArray("crop");
            crop=c==null?new float[]{0,0,1,1}:coords(c);
        }
    }

    AuthoredUiView(Context context) { super(context); setWillNotDraw(false); }
    void content(Frame next) {
        if(frame==next)return;
        frame=next;
        invalidate();
    }
    void setAssets(String[] ids,String[] files) {
        paths.clear();images.clear();failed.clear();reported.clear();decodedBytes=0;
        if(ids.length==files.length && ids.length<=MAX_ASSETS) {
            for(int i=0;i<ids.length;i++)paths.put(ids[i],files[i]);
        }
        invalidate();
    }

    private static float[] coords(JSONArray a) throws JSONException {
        if(a.length()!=4)throw new JSONException("Bad Android UI rectangle");
        final float[] v=new float[4];
        for(int i=0;i<4;i++){
            v[i]=(float)a.getDouble(i);
            if(!Float.isFinite(v[i]))throw new JSONException("Nonfinite Android UI rectangle");
        }
        return v;
    }
    private static RectF rect(JSONArray a) throws JSONException {
        final float[] v=coords(a);return new RectF(v[0],v[1],v[0]+v[2],v[1]+v[3]);
    }
    static int argb(long rgba) { return (int)(((rgba&255L)<<24)|((rgba>>>8)&0xffffffL)); }
    private static Integer optColor(JSONObject o,String k) throws JSONException {
        return o.has(k)?Integer.valueOf(argb(o.getLong(k))):null;
    }
    private static int blend(int a,int b,float x) {
        return Color.argb(Color.alpha(a),Math.round(Color.red(a)*(1-x)+Color.red(b)*x),
            Math.round(Color.green(a)*(1-x)+Color.green(b)*x),Math.round(Color.blue(a)*(1-x)+Color.blue(b)*x));
    }
    private static int buttonColor(Item it){
        if(it.disabled)return it.disabledColor!=null?it.disabledColor:blend(it.color,Color.BLACK,.45f);
        if(it.pressed)return it.press!=null?it.press:blend(it.color,Color.WHITE,.29f);
        if(it.hovered)return it.hover!=null?it.hover:blend(it.color,Color.WHITE,.16f);
        if(it.focused)return it.focus!=null?it.focus:blend(it.color,Color.WHITE,.12f);
        return it.color;
    }
    private void fill(Canvas c,RectF box,float radius,int color,Integer to){
        paint.setShader(null);paint.setColorFilter(null);paint.setStyle(Paint.Style.FILL);paint.setColor(color);
        if(to!=null && box.height()>0 && color!=to) { paint.setAlpha(255);paint.setShader(new LinearGradient(
            box.left,box.top,box.left,box.bottom,color,to,Shader.TileMode.CLAMP)); }
        c.drawRoundRect(box,radius,radius,paint);paint.setShader(null);
    }
    private void stroke(Canvas c,Item it,float radius){
        if(it.stroke==null)return;
        paint.setShader(null);paint.setColor(it.stroke);paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(Math.max(1,frame.scale));
        c.drawRoundRect(it.box,radius,radius,paint);
        paint.setStyle(Paint.Style.FILL);
    }

    @Override protected void onDraw(Canvas c){
        final Frame now=frame;
        if(now==null||!now.active||now.width!=getWidth()||now.height!=getHeight())return;
        for(Item it:now.items){
            final int n=c.save();
            if(c.clipRect(it.clip)){
                final float radius=Math.min(it.radius*now.scale,Math.min(it.box.width(),it.box.height())*.5f);
                switch(it.kind){
                    case RECT: fill(c,it.box,radius,it.color,it.to);stroke(c,it,radius);break;
                    case BUTTON: fill(c,it.box,radius,buttonColor(it),it.to);stroke(c,it,radius);break;
                    case TEXT: text(c,it,now);break;
                    case IMAGE: image(c,it,radius);break;
                    case PROGRESS: progress(c,it,radius);break;
                    default: break;
                }
            }
            c.restoreToCount(n);
        }
    }
    private void text(Canvas c,Item it,Frame f){
        final int width=Math.max(1,Math.round(it.box.width()));
        letters.setColor(it.color);letters.setTextSize(Math.max(1,it.size*f.scale));letters.setTextLocale(f.locale);
        letters.setTypeface(Typeface.create(it.font.equals("system")?null:(it.font.equals("mono")?
            "monospace":it.font.equals("sans")?"sans-serif":it.font),it.bold?Typeface.BOLD:Typeface.NORMAL));
        letters.setTextAlign(Paint.Align.LEFT);
        if(it.overflow==2){
            final Layout.Alignment align=it.align==1?Layout.Alignment.ALIGN_CENTER:
                it.align==2?Layout.Alignment.ALIGN_OPPOSITE:Layout.Alignment.ALIGN_NORMAL;
            final StaticLayout rows=StaticLayout.Builder.obtain(it.text,0,it.text.length(),letters,width)
                .setAlignment(align).setIncludePad(false).build();
            final int keep=c.save();c.translate(it.box.left,it.box.top);rows.draw(c);c.restoreToCount(keep);
        }else{
            final String one=it.text.replace('\n',' ').replace('\r',' ');
            final String line=it.overflow==1?TextUtils.ellipsize(one,letters,width,TextUtils.TruncateAt.END).toString():one;
            final float w=letters.measureText(line);
            final float x=it.align==1?it.box.centerX()-w*.5f:
                it.align==2?it.box.right-w:it.box.left;
            c.drawText(line,x,it.box.top-letters.ascent(),letters);
        }
    }
    private void progress(Canvas c,Item it,float radius){
        fill(c,it.box,radius,it.color,null);
        final float w=it.box.width()*Math.max(0,Math.min(1,it.value));
        if(w>0){
            final RectF portion=new RectF(it.reverse?it.box.right-w:it.box.left,it.box.top,
                it.reverse?it.box.right:it.box.left+w,it.box.bottom);
            final int save=c.save();path.reset();path.addRoundRect(it.box,radius,radius,Path.Direction.CW);
            c.clipPath(path);c.clipRect(portion);
            fill(c,it.box,radius,it.to==null?Color.WHITE:it.to,it.fillTo);
            c.restoreToCount(save);
        }
        stroke(c,it,radius);
    }
    private void image(Canvas c,Item it,float radius){
        final Bitmap bmp=bitmap(it.asset);
        if(bmp==null){
            fill(c,it.box,radius,0x88425573,null);
            paint.setColor(0xffaab9cb);paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(Math.max(1,frame.scale*2));
            final float l=it.box.left+it.box.width()*.36f,r=it.box.right-it.box.width()*.36f;
            final float t=it.box.top+it.box.height()*.36f,b=it.box.bottom-it.box.height()*.36f;
            c.drawLine(l,t,r,b,paint);c.drawLine(l,b,r,t,paint);paint.setStyle(Paint.Style.FILL);return;
        }
        final float bw=bmp.getWidth(),bh=bmp.getHeight();
        float sx=it.crop[0]*bw,sy=it.crop[1]*bh,sw=it.crop[2]*bw,sh=it.crop[3]*bh;
        if(!(sw>0&&sh>0))return;
        final RectF dst=new RectF(it.box);
        if(it.fit==0){ // contain, after atlas crop
            final float k=Math.min(dst.width()/sw,dst.height()/sh);
            final float dw=sw*k,dh=sh*k;
            dst.inset((dst.width()-dw)*.5f,(dst.height()-dh)*.5f);
        }else if(it.fit==1){ // cover, centered inside the authored crop
            final float k=Math.max(dst.width()/sw,dst.height()/sh);
            final float cw=dst.width()/k,ch=dst.height()/k;
            sx+=(sw-cw)*.5f;sy+=(sh-ch)*.5f;sw=cw;sh=ch;
        }
        final float kx=dst.width()/sw,ky=dst.height()/sh;
        final RectF image=new RectF(dst.left-sx*kx,dst.top-sy*ky,
            dst.left+(bw-sx)*kx,dst.top+(bh-sy)*ky);
        final int save=c.save();
        if(radius>0){path.reset();path.addRoundRect(it.box,radius,radius,Path.Direction.CW);c.clipPath(path);}
        c.clipRect(dst);
        paint.setShader(null);paint.setColor(Color.WHITE);paint.setAlpha(Color.alpha(it.color));
        if((it.color&0xffffff)!=0xffffff){
            final float r=Color.red(it.color)/255f,g=Color.green(it.color)/255f,b=Color.blue(it.color)/255f;
            paint.setColorFilter(new ColorMatrixColorFilter(new ColorMatrix(new float[]{
                r,0,0,0,0, 0,g,0,0,0, 0,0,b,0,0, 0,0,0,1,0
            })));
        }
        c.drawBitmap(bmp,null,image,paint);
        paint.setColorFilter(null);paint.setAlpha(255);c.restoreToCount(save);
    }
    private Bitmap bitmap(String id){
        final Bitmap cached=images.get(id);if(cached!=null)return cached;
        if(failed.contains(id))return null;
        final String file=paths.get(id);
        try{
            if(file==null)throw new IllegalArgumentException("unregistered ID");
            final File f=new File(file);
            if(!f.isFile()||f.length()<12||f.length()>MAX_FILE)throw new IllegalArgumentException("invalid image size");
            final BitmapFactory.Options bounds=new BitmapFactory.Options();
            bounds.inJustDecodeBounds=true;
            BitmapFactory.decodeFile(file,bounds);
            final int w=bounds.outWidth,h=bounds.outHeight;
            if(w<=0||h<=0||w>MAX_EDGE||h>MAX_EDGE||
                !("image/png".equals(bounds.outMimeType)||"image/jpeg".equals(bounds.outMimeType)))
                throw new IllegalArgumentException("unsupported image header or dimensions");
            final BitmapFactory.Options options=new BitmapFactory.Options();
            options.inPreferredConfig=Bitmap.Config.ARGB_8888;options.inScaled=false;
            final Bitmap value=BitmapFactory.decodeFile(file,options);
            if(value==null)throw new IllegalArgumentException("cannot decode");
            final long size=value.getAllocationByteCount();
            if(size<=0||size>MAX_DECODED)throw new IllegalArgumentException("decoded image exceeds cache budget");
            while(!images.isEmpty()&&(images.size()>=MAX_IMAGES||decodedBytes+size>MAX_DECODED)){
                final Map.Entry<String,Bitmap> oldest=images.entrySet().iterator().next();
                decodedBytes-=oldest.getValue().getAllocationByteCount();images.remove(oldest.getKey());
            }
            // Let the render thread finish reading evicted bitmaps. Java owns their lifetime.
            images.put(id,value);decodedBytes+=size;return value;
        }catch(RuntimeException|OutOfMemoryError failure){
            if(failed.size()<MAX_ASSETS)failed.add(id);
            if(reported.size()<MAX_ASSETS && reported.add(id))
                Log.w("WaterEngineProject","ANDROID_UI_IMAGE_FALLBACK "+id+" ("+failure.getClass().getSimpleName()+")");
            return null;
        }
    }
}
