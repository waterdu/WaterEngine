package org.waterengine.project;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.media.SoundPool;
import android.util.Log;
import java.util.ArrayDeque;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/** WAV cue bank and stage music owned by the Activity thread and suspended offscreen. */
final class ProjectAudio implements AutoCloseable {
    private final AudioManager manager;
    private final AudioAttributes attrs=new AudioAttributes.Builder()
        .setUsage(AudioAttributes.USAGE_GAME).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
    private final SoundPool pool=new SoundPool.Builder().setMaxStreams(8).setAudioAttributes(attrs).build();
    private final Map<String,Integer> effects=new HashMap<>();
    private final Map<String,String> paths=new HashMap<>();
    private final Set<Integer> ready=new HashSet<>();
    private final AudioFocusRequest focus;
    private MediaPlayer music;
    private String current="";
    private float bgmMix=1,sfxMix=1;
    private boolean live,focused,closed,muted;
    private static final class Playing {final int id;final float gain;Playing(int i,float g){id=i;gain=g;}}
    private final ArrayDeque<Playing> playing=new ArrayDeque<>();

    ProjectAudio(Context c){
        manager=(AudioManager)c.getSystemService(Context.AUDIO_SERVICE);
        focus=new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(attrs)
            .setOnAudioFocusChangeListener(this::focusChanged).setWillPauseWhenDucked(true).build();
        pool.setOnLoadCompleteListener((p,id,status)->{if(status==0&&!closed)ready.add(id);});
    }
    void configure(String[] ids,String[] files){
        if(closed || ids.length!=files.length) return;
        for(int old:effects.values())pool.unload(old);
        effects.clear();paths.clear();ready.clear();
        for(int i=0;i<ids.length;++i){
            paths.put(ids[i],files[i]);int effect=pool.load(files[i],1);
            if(effect!=0)effects.put(ids[i],effect);
        }
    }
    private void focusChanged(int event){
        if(closed) return;
        focused=event==AudioManager.AUDIOFOCUS_GAIN;
        update();
    }
    void active(boolean next){
        if(closed||next==live)return;
        live=next;
        if(live&&manager!=null)focused=manager.requestAudioFocus(focus)==AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
        else{
            focused=false;
            if(manager!=null)manager.abandonAudioFocusRequest(focus);
        }
        update();
    }
    private void update(){
        if(live&&focused){pool.autoResume();if(music!=null&&!music.isPlaying())music.start();}
        else{pool.autoPause();if(music!=null&&music.isPlaying())music.pause();}
    }
    void bgm(String cue){
        if(closed||cue.equals(current))return;
        releaseMusic();current=cue;
        final String path=paths.get(cue);
        if(path==null)return;
        try{
            music=new MediaPlayer();music.setAudioAttributes(attrs);music.setDataSource(path);
            music.setLooping(true);music.prepare();applyMusicVolume();update();
        }catch(Exception ex){
            Log.w("WaterEngineProject","Android BGM unavailable",ex);releaseMusic();
        }
    }
    void mix(float bgm,float sfx,boolean silent){
        if(closed)return;
        bgmMix=Math.max(0,Math.min(1,bgm));sfxMix=Math.max(0,Math.min(1,sfx));muted=silent;
        applyMusicVolume();
        for(Playing stream:playing){
            final float v=muted?0:stream.gain*sfxMix;
            pool.setVolume(stream.id,v,v);
        }
    }
    private void applyMusicVolume(){
        if(music!=null){
            final float v=muted?0:.6f*bgmMix;
            music.setVolume(v,v);
        }
    }
    void cue(String id,float volume){
        if(closed||!live||!focused)return;
        if(id.equals(current))return;
        final Integer sound=effects.get(id);
        if(sound!=null&&ready.contains(sound)){
            final float gain=Math.max(0,Math.min(1,volume));
            final float v=muted?0:gain*sfxMix;
            final int stream=pool.play(sound,v,v,1,0,1);
            if(stream!=0){while(playing.size()>=8)playing.removeFirst();playing.addLast(new Playing(stream,gain));}
        }
    }
    private void releaseMusic(){
        if(music!=null){music.release();music=null;}
    }
    @Override public void close(){
        if(closed)return;
        active(false);closed=true;releaseMusic();pool.release();
    }
}
