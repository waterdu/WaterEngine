"""Small non-game regression: run directly using Python, no Blender required."""
import json
from pathlib import Path
import struct
import tempfile
import unittest

from append_animation_clip import append_clip, read_glb


def make(path, joint="Forearm", rotation=None):
    data=struct.pack("<10f",0.,1.,0.,0.,0.,1.,0.,.5,0.,.8660254)
    node={"name":joint}
    if rotation:node["rotation"]=rotation
    obj={
        "asset":{"version":"2.0"},"nodes":[node],"skins":[{"joints":[0]}],
        "buffers":[{"byteLength":len(data)}],
        "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8},{"buffer":0,"byteOffset":8,"byteLength":32}],
        "accessors":[
            {"bufferView":0,"componentType":5126,"count":2,"type":"SCALAR","min":[0.0],"max":[1.0]},
            {"bufferView":1,"componentType":5126,"count":2,"type":"VEC4"}],
        "animations":[{"name":"Original","samplers":[{"input":0,"output":1}],
                       "channels":[{"sampler":0,"target":{"node":0,"path":"rotation"}}]}]}
    j=json.dumps(obj).encode("utf8")
    j+=b" "*((-len(j))%4)
    path.write_bytes(struct.pack("<4sII",b"glTF",2,28+len(j)+len(data))+
        struct.pack("<I4s",len(j),b"JSON")+j+struct.pack("<I4s",len(data),b"BIN\0")+data)


class AppendAnimationTest(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        p=Path(self.tmp.name)
        self.a,self.b,self.c=(p/n for n in ("a.glb","b.glb","c.glb"))
        make(self.a);make(self.b)

    def test_append_keeps_existing_tracks_and_bytes(self):
        start=self.a.read_bytes()
        self.assertEqual(append_clip(self.a,self.b,"Original",self.c,"Version"),1)
        old,blob=read_glb(self.a)
        new,out=read_glb(self.c)
        self.assertEqual(self.a.read_bytes(),start)
        self.assertTrue(out.startswith(blob))
        self.assertEqual(old["animations"][0],new["animations"][0])
        self.assertEqual(new["animations"][1]["name"],"Version")
        for key in ("nodes","skins"):
            self.assertEqual(old[key],new[key])

    def test_incompatible_rest_transform_is_rejected(self):
        make(self.b,rotation=[.2,0,0,.98])
        with self.assertRaisesRegex(ValueError,"rest transform"):
            append_clip(self.a,self.b,"Original",self.c,"Version")
        self.assertFalse(self.c.exists())

    def test_invalid_names_do_not_touch_output(self):
        with self.assertRaisesRegex(ValueError,"already exists"):
            append_clip(self.a,self.b,"Original",self.c,"Original")
        with self.assertRaisesRegex(ValueError,"unique"):
            append_clip(self.a,self.b,"Absent",self.c,"Version")
        self.assertFalse(self.c.exists())


if __name__=="__main__":
    unittest.main()
