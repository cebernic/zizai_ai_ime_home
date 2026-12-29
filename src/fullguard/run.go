package main
import("testing";"os";"fmt";"encoding/json";"zizai/internal/modeldata")
func TestGuardReplay(t *testing.T){
 type sample struct{Key,Left,Right,Want string}
 var all []sample
 for _,file:=range []string{"ime-head2head/cases.json","abc/extra.json","fullguard/held.json"}{
 var a []sample;b,e:=os.ReadFile("../../.local/"+file);if e!=nil{t.Fatal(e)};if err:=json.Unmarshal(b,&a);err!=nil{t.Fatal(err)};all=append(all,a...)}
 for _,spec:=range modeldata.All {
 dev:=os.Getenv("DEVICE")
 if dev!="CUDA.0" && spec.Size!="20m"{continue}
 m:=modelWorker{dir:os.Getenv("BASE"),runtimeModel:runtimeModel{modelID:spec.ID(),maxTokens:spec.Window,selected:dev}}
 defer m.close()
 f,e:=os.Create("../../.local/fullguard/"+dev+spec.Size+".jsonl");if e!=nil{t.Fatal(e)};defer f.Close()
 enc:=json.NewEncoder(f)
 for i,x:=range all {
 p,e:=prepare(snapshot{Pinyin:x.Key,Edit:x.Left,After:x.Right,Lab:true,Paused:true,Tokens:128});if e!=nil{t.Fatal(e)}
 v,e:=m.infer(query{Pinyin:x.Key,Context:p.Context,After:p.After,Tokens:128,Device:dev,Scope:"abc-A"})
 r:=v.Result;if e!=nil||r.Fallback!=""||!r.Generated||r.LMUsed>128||r.Used>128 {t.Fatal(i,e,r)}
 if len(r.Ranking)>0 && r.Ranking[0].Protected {fmt.Println(dev,spec.Size,i,x.Key,r.Ranking[1].Word,"->",r.Ranking[0].Word,x.Want)}
 if i==150 && (len(r.Ranking)==0||r.Ranking[0].Word!=x.Want){t.Error("miss",spec.Size,r)}
 for j:=2;j<len(r.Ranking);j++{if r.Ranking[j].Score>r.Ranking[j-1].Score{t.Fatal(i)}}
 if e:=enc.Encode(struct{Index int; Key,Want string; Result result}{i,x.Key,x.Want,r});e!=nil{t.Fatal(e)}
 }
 m.close();f.Close();fmt.Println("done",dev,spec.Size,len(all))
 }
}
