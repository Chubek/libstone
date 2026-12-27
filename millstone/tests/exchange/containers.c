#define MULIB_IMPL_ARRAYCONTAINER
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_CRC32
#define MULIB_IMPL_DEFLATE
#define MULIB_IMPL_ZIP
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_JSON
#define MULIB_IMPL_VARINT
#define MULIB_IMPL_PROTOBUF
#define MULIB_IMPL_FLATBUFFERS
#define MULIB_IMPL_BYCUTILS
#define MULIB_IMPL_NPY
#define MULIB_IMPL_NPZ
#define MULIB_IMPL_SAFETENSORS
#define MULIB_IMPL_ZARR
#define MULIB_IMPL_AVRO_OCF
#define MULIB_IMPL_GGUF
#define MULIB_IMPL_ARROWIPC
#define MULIB_IMPL_FEATHER
#define MULIB_IMPL_PARQUET
#define MULIB_IMPL_ORC
#define MULIB_IMPL_HDF5
#define MULIB_IMPL_NETCDF
#include "mulib-npy.h"
#include "mulib-npz.h"
#include "mulib-safetensors.h"
#include "mulib-zarr.h"
#include "mulib-avro-ocf.h"
#include "mulib-gguf.h"
#include "mulib-arrowipc.h"
#include "mulib-feather.h"
#include "mulib-parquet.h"
#include "mulib-orc.h"
#include "mulib-hdf5.h"
#include "mulib-netcdf.h"
#include <assert.h>
#include "fixtures-containers.h"

static void
load(const char *dir, const char *name, mulib_buffer_t *b)
{
  char path[2048];
  unsigned char tmp[4096];
  FILE *f;
  size_t n;
  if (!dir)
    {
      for (size_t i=0;i<sizeof mulib_container_fixtures/sizeof *mulib_container_fixtures;++i)
        if (!strcmp(name,mulib_container_fixtures[i].name))
          {
            assert(mulib_buffer_append(b,mulib_container_fixtures[i].data,
                                       mulib_container_fixtures[i].size));
            return;
          }
      assert(!"missing embedded fixture");
    }
  assert (snprintf(path,sizeof path,"%s/%s",dir,name) < (int)sizeof path);
  f=fopen(path,"rb"); assert(f);
  while ((n=fread(tmp,1,sizeof tmp,f))) assert(mulib_buffer_append(b,tmp,n));
  assert(!ferror(f)); fclose(f);
}
static void
save(const char *dir, const char *name, const mulib_buffer_t *b)
{
  char path[2048];
  FILE *f;
  assert (snprintf(path,sizeof path,"%s/%s",dir,name) < (int)sizeof path);
  f=fopen(path,"wb"); assert(f);
  assert(fwrite(b->data,1,b->length,f)==b->length);
  assert(!fclose(f));
}
static void
numpy_test(const char *dir)
{
  mulib_npy_t a, b;
  mulib_buffer_t bytes={0}, decoded={0};
  mulib_zip_writer_t writer={0};
  mulib_zip_reader_t reader={0};
  unsigned char data[]={0,0,0,1,0,0,0,2,0,0,0,3,0,0,0,4};
  size_t index[]={1,1}, offset;
  memset(&a,0,sizeof a);
  assert(mulib_arraycontainer_dtype_parse(">i4",3,&a.dtype));
  a.shape.rank=2; a.shape.dims[0]=2; a.shape.dims[1]=2;
  a.data=data; a.size=sizeof data;
  assert(mulib_arraycontainer_offset(&a.shape,4,index,&offset)&&offset==12);
  assert(mulib_npy_write(&a,&bytes));
  assert(mulib_npy_open(bytes.data,bytes.length,4096,&b));
  assert(b.shape.rank==2 && b.dtype.byteorder=='>' && b.size==sizeof data && !memcmp(data,b.data,b.size));
  for (size_t i=0;i<bytes.length;++i) assert(!mulib_npy_open(bytes.data,i,4096,&b));
  if(dir) save(dir,"native.npy",&bytes);
  assert(mulib_npz_add(&writer,"sample",&a,8)==0);
  assert(mulib_zip_finish(&writer)==0);
  if(dir) save(dir,"native.npz",&writer.bytes);
  assert(mulib_npz_open(&reader,writer.bytes.data,writer.bytes.length,10,4096)==0);
  assert(mulib_npz_extract(&reader,0,4096,4096,&decoded,&b)==0 && b.size==sizeof data);
  mulib_buffer_free(&decoded); mulib_zip_close(&reader); mulib_zip_writer_free(&writer);
  mulib_buffer_free(&bytes);
  {
      load(dir,"array.npy",&bytes);
      assert(mulib_npy_open(bytes.data,bytes.length,4096,&b) && b.shape.rank==2 && b.shape.dims[1]==3 && b.size==24);
      mulib_buffer_free(&bytes);
      for (int i=0;i<2;++i)
        {
          load(dir,i ? "array-compressed.npz" : "array.npz",&bytes);
          assert(mulib_npz_open(&reader,bytes.data,bytes.length,10,4096)==0);
          assert(reader.count == (i ? 1u : 2u));
          assert(mulib_npz_extract(&reader,0,4096,4096,&decoded,&b)==0);
          assert(b.size==24 && b.dtype.byteorder=='>');
          mulib_buffer_free(&decoded); mulib_zip_close(&reader); mulib_buffer_free(&bytes);
        }
    }
}
static void
safe_test(const char *dir)
{
  mulib_safetensors_tensor_t tensors[2];
  mulib_safetensors_t reader={0};
  mulib_buffer_t bytes={0};
  unsigned char payload[]={42,0,0,0,5,0,0,0};
  memset(tensors,0,sizeof tensors);
  tensors[0].name="x"; tensors[0].name_length=1; tensors[0].dtype=MULIB_SAFETENSORS_I32;
  tensors[0].shape.rank=1; tensors[0].shape.dims[0]=2;
  tensors[0].data=payload; tensors[0].size=8;
  tensors[1].name="empty"; tensors[1].name_length=5; tensors[1].dtype=MULIB_SAFETENSORS_F32;
  tensors[1].shape.rank=1;
  assert(mulib_safetensors_write(tensors,2,NULL,65536,&bytes));
  assert(mulib_safetensors_open(bytes.data,bytes.length,65536,8,&reader));
  assert(reader.count==2);
  assert(mulib_safetensors_find(&reader,"x",1)->size==8);
  assert(mulib_safetensors_find(&reader,"empty",5)->size==0);
  mulib_safetensors_close(&reader);
  assert(!mulib_safetensors_open(bytes.data,bytes.length-1,65536,8,&reader));
  if(dir) save(dir,"native.safetensors",&bytes);
  mulib_buffer_free(&bytes);
  {
    unsigned char prefix[8];
    const char *bad="{\"x\":{\"dtype\":\"I8\",\"shape\":[1],\"data_offsets\":[0,1]},\"x\":{\"dtype\":\"I8\",\"shape\":[1],\"data_offsets\":[0,1]}}";
    mulib_ct_store_(prefix,8,strlen(bad),0);
    assert(mulib_buffer_append(&bytes,prefix,8)&&mulib_buffer_append(&bytes,bad,strlen(bad))&&mulib_buffer_append(&bytes,"a",1));
    assert(!mulib_safetensors_open(bytes.data,bytes.length,65536,8,&reader));
    mulib_buffer_free(&bytes);
  }
  {
      load(dir,"oracle.safetensors",&bytes);
      assert(mulib_safetensors_open(bytes.data,bytes.length,65536,8,&reader));
      assert(mulib_safetensors_find(&reader,"x",1)->size==8);
      mulib_safetensors_close(&reader); mulib_buffer_free(&bytes);
    }
}
static void
zarr_test(const char *dir)
{
  static const char json[]="{\"shape\":[3,4],\"chunks\":[2,2],\"dtype\":\"<i4\",\"order\":\"C\",\"compressor\":null,\"filters\":null,\"fill_value\":0.5,\"zarr_format\":2}";
  mulib_zarr_t z={0}, q={0};
  mulib_buffer_t bytes={0};
  size_t indices[]={1,1}, extents[2], n;
  unsigned char chunk[16]={0};
  char key[64];
  assert(mulib_zarr_open(json,strlen(json),4096,&z));
  assert(mulib_zarr_chunk_key(&z,indices,key,sizeof key)&&!strcmp(key,"1.1"));
  assert(mulib_zarr_chunk_size(&z,&n)&&n==sizeof chunk);
  assert(mulib_zarr_chunk_validate(&z,indices,chunk,sizeof chunk,extents)&&extents[0]==1&&extents[1]==2);
  assert(!mulib_zarr_chunk_validate(&z,indices,chunk,sizeof chunk-1,extents));
  assert(mulib_zarr_write(&z,&bytes));
  assert(mulib_zarr_open((const char*)bytes.data,bytes.length,4096,&q));
  if(dir) save(dir,"native.zarray",&bytes);
  mulib_zarr_close(&q); mulib_zarr_close(&z); mulib_buffer_free(&bytes);
  load(dir,"oracle.zarray",&bytes);
  assert(mulib_zarr_open((const char*)bytes.data,bytes.length,4096,&z));
  mulib_buffer_free(&bytes);
  load(dir,"oracle.zarr.chunk",&bytes);
  assert(mulib_zarr_chunk_validate(&z,indices,bytes.data,bytes.length,extents));
  assert(mulib_ct_load_(bytes.data,4,0)==10 && mulib_ct_load_(bytes.data+4,4,0)==11);
  mulib_zarr_close(&z); mulib_buffer_free(&bytes);
}
static void
avro_test(const char *dir)
{
  unsigned char sync[16]={1,2,3,4};
  unsigned char records[]={6,10,16};
  mulib_avro_ocf_t r={0};
  mulib_avro_ocf_block_t b;
  mulib_buffer_t bytes={0}, decoded={0};
  for (int codec=0;codec<2;++codec)
    {
      assert(mulib_avro_ocf_write_header("\"int\"",5,(mulib_avro_ocf_codec)codec,sync,&bytes));
      assert(mulib_avro_ocf_write_block(records,sizeof records,3,(mulib_avro_ocf_codec)codec,sync,&bytes));
      assert(mulib_avro_ocf_open(bytes.data,bytes.length,4096,20,&r));
      assert(mulib_avro_ocf_next(&r,3,4096,&b)==1&&b.count==3);
      assert(mulib_avro_ocf_decode(r.codec,&b,4096,&decoded));
      assert(decoded.length==sizeof records&&!memcmp(decoded.data,records,sizeof records));
      assert(mulib_avro_ocf_next(&r,3,4096,&b)==0);
      if(dir) save(dir,codec?"native-deflate.avro":"native.avro",&bytes);
      mulib_avro_ocf_close(&r); mulib_buffer_free(&decoded);
      bytes.data[bytes.length-1]^=1;
      assert(mulib_avro_ocf_open(bytes.data,bytes.length,4096,20,&r));
      assert(mulib_avro_ocf_next(&r,3,4096,&b)==-1);
      mulib_avro_ocf_close(&r); mulib_buffer_free(&bytes);
    }
  {
      load(dir,"oracle.avro",&bytes);
      assert(mulib_avro_ocf_open(bytes.data,bytes.length,4096,20,&r));
      assert(mulib_avro_ocf_next(&r,3,4096,&b)==1&&b.count==3);
      assert(mulib_avro_ocf_decode(r.codec,&b,4096,&decoded)&&decoded.length==3&&!memcmp(decoded.data,records,3));
      mulib_avro_ocf_close(&r); mulib_buffer_free(&bytes); mulib_buffer_free(&decoded);
    }
}
static void
gguf_test(const char *dir)
{
  mulib_gguf_t g={0};
  mulib_gguf_tensor_t t;
  mulib_gguf_metadata_t m;
  mulib_buffer_t value={0}, bytes={0};
  unsigned char data[]={0,0,128,63};
  memset(&t,0,sizeof t); memset(&m,0,sizeof m);
  t.name=(const unsigned char*)"weight"; t.name_length=6; t.rank=1; t.type=0; t.dims[0]=1; t.data=data; t.size=4;
  m.key=(const unsigned char*)"general.architecture"; m.key_length=20; m.value.type=MULIB_GGUF_STRING;
  assert(mulib_gguf_put_text(&value,"test",4,0));
  m.value.data=value.data; m.value.size=value.length;
  assert(mulib_gguf_write(&m,1,&t,1,0,100,&bytes));
  assert(mulib_gguf_open(bytes.data,bytes.length,4096,10,100,&g));
  assert(g.n_tensors==1&&g.n_metadata==1&&g.tensors[0].size==4&&!memcmp(g.tensors[0].data,data,4));
  mulib_gguf_close(&g);
  if(dir) save(dir,"native.gguf",&bytes);
  mulib_buffer_free(&bytes); mulib_buffer_free(&value);
  {
      load(dir,"oracle.gguf",&bytes);
      assert(mulib_gguf_open(bytes.data,bytes.length,4096,10,100,&g));
      assert(g.n_tensors==1&&g.tensors[0].size==8);
      mulib_gguf_close(&g); mulib_buffer_free(&bytes);
    }
}
static void
orc_rle_test(void)
{
  const unsigned char bytes[]={0,2, 0xfd, 1,3,5};
  unsigned char out[8]={0};
  uint64_t ints[9]={0}; size_t written;
  const unsigned char rle[]={0,1,6,0xff,16}; /* 3,4,5 then 8 */
  assert(mulib_orc_byte_rle_decode(bytes,sizeof bytes,out,sizeof out,&written)&&written==6);
  assert(out[0]==2&&out[2]==2&&out[3]==1&&out[5]==5);
  assert(mulib_orc_rlev1_decode(rle,sizeof rle,1,ints,9,&written)&&written==4);
  assert(ints[0]==3&&ints[1]==4&&ints[2]==5&&ints[3]==8);
  assert(!mulib_orc_rlev1_decode(rle,sizeof rle,1,ints,3,&written));
}
static void
arrow_test(const char *dir)
{
  mulib_arrowipc_file_t f;
  mulib_arrowipc_message_t m;
  mulib_arrowipc_column_t c;
  mulib_buffer_t bytes={0};
  mulib_binfile_t text;
  uint64_t bits;
  size_t cursor=0;
  for(int i=0;i<2;++i)
    {
      load(dir,i?"table.feather":"table.arrow",&bytes);
      assert(i?mulib_feather_open(bytes.data,bytes.length,65536,10,&f):mulib_arrowipc_open_file(bytes.data,bytes.length,65536,10,&f));
      assert(f.n_batches==1&&mulib_arrowipc_file_message(&f,0,0,&m));
      assert(mulib_arrowipc_column(&f.schema,&m,0,10,10,&c));
      assert(mulib_arrowipc_value_bits(&c,2,&bits)==1&&bits==8);
      assert(mulib_arrowipc_column(&f.schema,&m,1,10,10,&c));
      assert(mulib_arrowipc_value_bytes(&c,1,&text)==0);
      assert(mulib_arrowipc_value_bytes(&c,2,&text)==1&&text.size==3&&!memcmp(text.data,"abc",3));
      assert(mulib_arrowipc_column(&f.schema,&m,2,10,10,&c));
      assert(mulib_arrowipc_value_bits(&c,0,&bits)==1&&bits==1);
      assert(mulib_arrowipc_value_bits(&c,2,&bits)==0);
      mulib_buffer_free(&bytes);
    }
  load(dir,"table-stream.arrow",&bytes);
  assert(mulib_arrowipc_next(bytes.data,bytes.length,65536,65536,&cursor,&m)==1&&m.kind==MULIB_ARROWIPC_SCHEMA);
  {
    mulib_flatbuffers_table_t schema=m.header;
    assert(mulib_arrowipc_next(bytes.data,bytes.length,65536,65536,&cursor,&m)==1&&m.kind==MULIB_ARROWIPC_RECORD_BATCH);
    assert(mulib_arrowipc_column(&schema,&m,0,10,10,&c));
  }
  assert(mulib_arrowipc_next(bytes.data,bytes.length,65536,65536,&cursor,&m)==0&&cursor==bytes.length);
  mulib_buffer_free(&bytes);
}
static void
parquet_test(const char *dir)
{
  mulib_parquet_t file;
  mulib_parquet_row_group_t group;
  mulib_parquet_column_t column;
  mulib_parquet_page_t page;
  mulib_parquet_plain_t plain;
  mulib_buffer_t bytes={0};
  mulib_binfile_t path;
  size_t cursor;
  uint64_t bits;
  load(dir,"table.parquet",&bytes);
  assert(mulib_parquet_open(bytes.data,bytes.length,65536,65536,&file)&&file.num_rows==3&&file.row_groups==1);
  assert(mulib_parquet_row_group(&file,0,65536,&group)&&group.column_count==1);
  assert(mulib_parquet_column(&file,&group,0,65536,&column)&&column.num_values==3);
  assert(mulib_parquet_path_at(&column,0,100,&path)&&path.size==1&&path.data[0]=='a');
  cursor=column.first_page_offset;
  assert(mulib_parquet_next_page(&file,&column,65536,&cursor,&page)==1&&page.has_crc);
  assert(mulib_parquet_plain_open(&page,&column,0,0,0,10,&plain));
  assert(mulib_parquet_plain_bits(&plain,2,&bits)&&bits==8);
  assert(mulib_parquet_next_page(&file,&column,65536,&cursor,&page)==0);
  mulib_buffer_free(&bytes);
}
static void
orc_test(const char *dir)
{
  mulib_orc_t file;
  mulib_orc_footer_t footer;
  mulib_orc_stripe_t stripe;
  mulib_buffer_t bytes={0}, decoded={0};
  mulib_binfile_t data;
  for(int i=0;i<2;++i)
    {
      load(dir,i?"table-zlib.orc":"table.orc",&bytes);
      assert(mulib_orc_open(bytes.data,bytes.length,&file));
      assert(mulib_orc_decode_stream(&file,file.footer,65536,NULL,NULL,&decoded));
      data.data=decoded.data; data.size=decoded.length;
      assert(mulib_orc_footer_open(&file,data,65536,&footer)&&footer.row_count==3&&footer.stripes==1);
      assert(mulib_orc_stripe(&file,&footer,0,65536,&stripe)&&stripe.row_count==3);
      mulib_buffer_free(&bytes); mulib_buffer_free(&decoded);
    }
}
static void
scientific_test(const char *dir)
{
  mulib_netcdf_t nc={0};
  mulib_hdf5_superblock_t h;
  mulib_buffer_t bytes={0};
  mulib_binfile_t value;
  size_t indices[]={1,1};
  for(int i=0;i<2;++i)
    {
      load(dir,i?"cdf2.nc":"cdf1.nc",&bytes);
      assert(mulib_netcdf_open(bytes.data,bytes.length,65536,100,&nc));
      assert(nc.version==(unsigned)(i+1)&&nc.n_variables==2&&nc.num_records==2);
      assert(mulib_netcdf_element(&nc,0,indices,&value)&&value.size==4&&mulib_ct_load_(value.data,4,1)==4);
      assert(mulib_netcdf_element(&nc,1,indices,&value)&&value.size==1&&value.data[0]==8);
      mulib_netcdf_close(&nc); mulib_buffer_free(&bytes);
    }
  for(int i=0;i<2;++i)
    {
      load(dir,i?"latest.h5":"native.h5",&bytes);
      assert(mulib_hdf5_superblock(bytes.data,bytes.length,4096,&h));
      if(i) {assert(h.version>=2); bytes.data[h.offset+h.size-1]^=1; assert(!mulib_hdf5_superblock(bytes.data,bytes.length,4096,&h));}
      mulib_buffer_free(&bytes);
    }
}
int
main(int argc,char **argv)
{
  const char *dir=argc>1?argv[1]:NULL;
  numpy_test(dir); safe_test(dir); zarr_test(dir); avro_test(dir); gguf_test(dir);
  orc_rle_test(); arrow_test(dir); parquet_test(dir); orc_test(dir); scientific_test(dir);
  puts("container tests passed");
  return 0;
}
