// VML_PY v2, up to [4,512]. One model per worker process, reclaimed at worker exit.
#include <cuda_runtime.h>
#include <cuda_fp16.h>
#include <cublas_v2.h>
#include <mma.h>
#include <cstdio>

using namespace nvcuda;
constexpr int V=12288, M=32;
static int D,F,KV,Layers,Limit,Stride;
#define API extern "C" __declspec(dllexport) int
#define CHECK(x) do { if ((x)!=0) return __LINE__; } while(0)
static int N;
static half *prefix;
static half *w[210], *x, *h, *qkv, *a, *gate, *up;
static int *ids, *pos;
static float *out;
static cublasHandle_t handle;

API describe(int index,char* name) {
    cudaDeviceProp p{};
    CHECK(cudaGetDeviceProperties(&p,index));
    if(p.major*10+p.minor<75) return -1;
    snprintf(name,256,"%s",p.name);
    return 0;
}
API deviceLuid(int index, char* bytes) {
    cudaDeviceProp p{};
    CHECK(cudaGetDeviceProperties(&p,index));
    for(int i=0;i<8;++i)bytes[i]=p.luid[i];
    return 0;
}
API countDevices() {
    int n=0;
    return cudaGetDeviceCount(&n)==cudaSuccess ? n:0;
}
API initVime(int index, const half** host, const int* sizes, int hidden, int count) {
    if(hidden!=384 && hidden!=1024 && hidden!=1792) return -1;
    D=hidden;
    bool rope=D==1792;
    F=rope?4608:D==1024?2560:960;
    Layers=rope?23:D==1024?15:9;
    Limit=rope?512:128;
    KV=rope?448:D;
    Stride=rope?9:7;
    if(count!=3+Layers*Stride) return -1;
    int layout[]={D,(D+2*KV)*D,D*D,D,F*D,F*D,D*F,64,64};
    CHECK(cudaSetDevice(index));
    CHECK(cublasCreate(&handle));
    for(int i=0;i<count;i++) {
        int expected=i==0?V*D:i==1?Limit*(rope?64:D):layout[(i-2)%Stride];
        if(sizes[i]!=expected||!host[i]) return -1;
        size_t bytes=sizes[i]*sizeof(half);
        CHECK(cudaMalloc(&w[i],bytes));
        CHECK(cudaMemcpy(w[i],host[i],bytes,cudaMemcpyHostToDevice));
    }
    N=4*Limit;
    CHECK(cudaMalloc(&prefix,Layers*Limit*2*KV*sizeof(half)));
    CHECK(cudaMalloc(&x,N*D*2)); CHECK(cudaMalloc(&h,N*D*2));
    CHECK(cudaMalloc(&qkv,N*D*6)); CHECK(cudaMalloc(&a,N*D*2));
    CHECK(cudaMalloc(&gate,N*F*2)); CHECK(cudaMalloc(&up,N*F*2));
    CHECK(cudaMalloc(&ids,N*4)); CHECK(cudaMalloc(&pos,M*4));
    CHECK(cudaMalloc(&out,M*V*4));
    return 0;
}

__global__ void embed(half* dst,const int* idx,const half* tok,const half* pe,int width,int past,int D) {
    int r=blockIdx.x, c=threadIdx.x;
    for(;c<D;c+=blockDim.x){
        half token=tok[idx[r]*D+c];
        dst[r*D+c]=pe?__hadd(token,pe[min(127,past+r%width)*D+c]):token;
    }
}
__device__ float sumWarp(float x) {
    for(int s=16;s;s/=2) x+=__shfl_xor_sync(0xffffffff,x,s);
    return x;
}
__global__ void norm(const half* src,half* dst,const half* scale,const int* rows,int D) {
    int r=blockIdx.x, c=threadIdx.x;
    int off=(rows?rows[r]:r)*D;
    float v[56],ss=0;
    for(int j=0;j<D/32;j++) { v[j]=src[off+c+32*j]; ss+=v[j]*v[j]; }
    float mul=rsqrtf(sumWarp(ss)/D+1e-5f);
    for(int j=0;j<D/32;j++) dst[r*D+c+j*32]=v[j]*mul*float(scale[c+j*32]);
}
// Per-head Q/K RMS normalization followed by rotate-half RoPE.
// GQA shares each rotated key among four query heads.
__global__ void rotate(half* z,const half* qs,const half* ks,const half* table,int width,int past){
    constexpr int d=1792,kv=448;
    int row=blockIdx.x, head=blockIdx.y, lane=threadIdx.x;
    half* x=z+row*(d+2*kv)+head*64+lane;
    auto scale=head<28?qs:ks;
    auto trig=table+min(511,past+row%width)*64;
    float a=x[0],b=x[32];
    float inv=rsqrtf(sumWarp(a*a+b*b)/64+1.e-5f);
    a*=inv*float(scale[lane]); b*=inv*float(scale[lane+32]);
    float c=trig[lane],s=trig[lane+32];
    x[0]=a*c-b*s; x[32]=a*s+b*c;
}
// Each lane covers two contiguous features of a head. All lanes participate
// in every causal dot product, including those beyond position 31.
__global__ void attention(const half* z,half* dst,half* cache,int width,int past,bool save,int D,int KV) {
    int row=blockIdx.x, head=blockIdx.y, lane=threadIdx.x;
    int local=row%width, col=head*64+lane*2;
    int stride=D+2*KV;
    int shared=head/(D/KV)*64+lane*2;
    const half* query=z+row*stride+col;
    const half* key0=z+row*stride+D+shared;
    if(save && head%(D/KV)==0) {
        for(int j=0;j<2;j++) {
            cache[row*2*KV+shared+j]=key0[j];
            cache[row*2*KV+shared+KV+j]=key0[KV+j];
        }
    }
    float q0=query[0],q1=query[1],maxScore=-1e30f,den=0,s0=0,s1=0;
    for(int i=0;i<=past+local;i++) {
        const half* key=i<past ? cache+i*2*KV+shared : key0+(i-past-local)*stride;
        float score=sumWarp(q0*float(key[0])+q1*float(key[1]))*0.125f;
        float next=fmaxf(maxScore,score);
        float decay=__expf(maxScore-next), weight=__expf(score-next);
        den=den*decay+weight;
        s0=s0*decay+weight*float(key[KV]);
        s1=s1*decay+weight*float(key[KV+1]);
        maxScore=next;
    }
    dst[row*D+col]=s0/den;
    dst[row*D+col+1]=s1/den;
}
__global__ void swiglu(half* g,const half* u) {
    int i=blockIdx.x*blockDim.x+threadIdx.x;
    float v=g[i];
    g[i]=v/(1.f+__expf(-v))*float(u[i]);
}
// Explicit tensor-core MMA for the tied vocabulary head. FP16 inputs, FP32 accumulation.
__global__ void project(const half* values,const half* vocab,float* logits,int D) {
    int row=blockIdx.y*16, col=blockIdx.x*16;
    wmma::fragment<wmma::matrix_a,16,16,16,half,wmma::row_major> left;
    wmma::fragment<wmma::matrix_b,16,16,16,half,wmma::col_major> right;
    wmma::fragment<wmma::accumulator,16,16,16,float> acc;
    wmma::fill_fragment(acc,0.f);
    for(int j=0;j<D;j+=16) {
        wmma::load_matrix_sync(left,values+row*D+j,D);
        wmma::load_matrix_sync(right,vocab+col*D+j,D);
        wmma::mma_sync(acc,left,right,acc);
    }
    wmma::store_matrix_sync(logits+row*V+col,acc,V,wmma::mem_row_major);
}
__global__ void logsoftmax(float* logits) {
    __shared__ float buf[256];
    int t=threadIdx.x;
    float* row=logits+blockIdx.x*V;
    float hi=-1e30f;
    for(int j=t;j<V;j+=256) hi=fmaxf(hi,row[j]);
    buf[t]=hi; __syncthreads();
    for(int s=128;s;s/=2){if(t<s)buf[t]=fmaxf(buf[t],buf[t+s]); __syncthreads();}
    hi=buf[0]; __syncthreads();
    float total=0;
    for(int j=t;j<V;j+=256) total+=__expf(row[j]-hi);
    buf[t]=total; __syncthreads();
    for(int s=128;s;s/=2){if(t<s)buf[t]+=buf[t+s]; __syncthreads();}
    float l=hi+logf(buf[0]);
    for(int j=t;j<V;j+=256) row[j]-=l;
}

static int linear(half* src,int wi,half* dst,int dim,int width,float beta=0.f) {
    float one=1.f;
    return cublasGemmEx(handle,CUBLAS_OP_T,CUBLAS_OP_N,width,N,dim,&one,
        w[wi],CUDA_R_16F,dim,src,CUDA_R_16F,dim,&beta,dst,CUDA_R_16F,width,
        CUBLAS_COMPUTE_32F,CUBLAS_GEMM_DEFAULT_TENSOR_OP);
}

API forward(const int* tokens,const int* positions,float* result,int width,int past,int save) {
    if(width<8 || width>Limit || width%8 || past<0 || past>=Limit || (save && past))return -1;
    N=save?width:4*width;
    CHECK(cudaMemcpy(ids,tokens,N*4,cudaMemcpyHostToDevice));
    if(!save) CHECK(cudaMemcpy(pos,positions,M*4,cudaMemcpyHostToDevice));
    embed<<<N,256>>>(x,ids,w[0],KV==D?w[1]:nullptr,width,past,D);
    int last=2+Stride*Layers;
    for(int i=2;i<last;i+=Stride) {
        norm<<<N,32>>>(x,h,w[i],nullptr,D);
        CHECK(linear(h,i+1,qkv,D,D+2*KV));
        if(KV!=D)rotate<<<dim3(N,35),32>>>(qkv,w[i+7],w[i+8],w[1],width,past);
        attention<<<dim3(N,D/64),32>>>(qkv,a,prefix+((i-2)/Stride)*Limit*2*KV,width,past,save!=0,D,KV);
        CHECK(linear(a,i+2,x,D,D,1.f));
        norm<<<N,32>>>(x,h,w[i+3],nullptr,D);
        CHECK(linear(h,i+4,gate,D,F));
        CHECK(linear(h,i+5,up,D,F));
        swiglu<<<N*F/256,256>>>(gate,up);
        CHECK(linear(gate,i+6,x,F,D,1.f));
    }
    if(save) return cudaGetLastError();
    norm<<<M,32>>>(x,h,w[last],pos,D);
    project<<<dim3(V/16,M/16),32>>>(h,w[0],out,D);
    logsoftmax<<<M,256>>>(out);
    CHECK(cudaGetLastError());
    CHECK(cudaMemcpy(result,out,M*V*4,cudaMemcpyDeviceToHost));
    return 0;
}
