/* Compile with HDF5/NetCDF development headers and -lhdf5 -lnetcdf. */
#define MULIB_IMPL_ARRAYCONTAINER
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_HDF5
#define MULIB_IMPL_NETCDF
#define MULIB_HDF5_NATIVE
#define MULIB_NETCDF_NATIVE
#include "mulib-hdf5.h"
#include "mulib-netcdf.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int
main(int argc,char **argv)
{
  char path[2048];
  mulib_hdf5_native_file_t h={-1};
  mulib_hdf5_native_info_t info;
  mulib_arraycontainer_dtype_t dtype;
  mulib_arraycontainer_shape_t shape;
  int32_t data[]={1,2,3,4}, result[4]={0};
  assert(argc==2);
  assert(snprintf(path,sizeof path,"%s/native.h5",argv[1])<(int)sizeof path);
  assert(mulib_hdf5_native_create(path,&h));
  assert(mulib_arraycontainer_dtype_parse("<i4",3,&dtype));
  { uint16_t x=1; dtype.byteorder=*(const unsigned char*)&x?'<':'>'; }
  memset(&shape,0,sizeof shape); shape.rank=2; shape.dims[0]=2; shape.dims[1]=2;
  assert(mulib_hdf5_native_write(&h,"/a",&dtype,&shape,data,sizeof data));
  assert(mulib_hdf5_native_close(&h)); assert(mulib_hdf5_native_open(path,&h));
  assert(mulib_hdf5_native_dataset(&h,"/a",&info)&&info.bytes==sizeof data);
  assert(mulib_hdf5_native_read(&h,"/a",result,sizeof result)&&!memcmp(result,data,sizeof data));
  assert(mulib_hdf5_native_close(&h));
  /* A v3 superblock with a user block exercises offset scanning and lookup3. */
  {
    hid_t create=H5Pcreate(H5P_FILE_CREATE), access=H5Pcreate(H5P_FILE_ACCESS), file;
    assert(create>=0&&access>=0);
    assert(H5Pset_userblock(create,512)>=0);
    assert(H5Pset_libver_bounds(access,H5F_LIBVER_LATEST,H5F_LIBVER_LATEST)>=0);
    assert(snprintf(path,sizeof path,"%s/latest.h5",argv[1])<(int)sizeof path);
    file=H5Fcreate(path,H5F_ACC_EXCL,create,access); assert(file>=0);
    H5Fclose(file); H5Pclose(create); H5Pclose(access);
  }
  for(unsigned version=1;version<=5;++version)
    {
      mulib_netcdf_native_file_t nc={-1};
      mulib_netcdf_native_info_t v;
      int dims[2], a,b;
      size_t start[]={0,0}, count[]={2,2};
      signed char byte_data[]={5,6,7,8}, byte_result[4]={0};
      if(version==3)continue;
      assert(snprintf(path,sizeof path,"%s/cdf%u.nc",argv[1],version)<(int)sizeof path);
      assert(mulib_netcdf_native_create(path,version,&nc));
      assert(mulib_netcdf_native_def_dim(&nc,"time",0,&dims[0]));
      assert(mulib_netcdf_native_def_dim(&nc,"x",2,&dims[1]));
      assert(mulib_netcdf_native_def_var(&nc,"a",MULIB_NETCDF_I32,2,dims,&a));
      assert(mulib_netcdf_native_def_var(&nc,"b",MULIB_NETCDF_I8,2,dims,&b));
      assert(mulib_netcdf_native_enddef(&nc));
      assert(mulib_netcdf_native_write(&nc,a,start,count,data,sizeof data));
      assert(mulib_netcdf_native_write(&nc,b,start,count,byte_data,sizeof byte_data));
      assert(mulib_netcdf_native_close(&nc));
      assert(mulib_netcdf_native_open(path,&nc));
      assert(mulib_netcdf_native_variable(&nc,"a",&a,&v)&&v.bytes==sizeof data);
      assert(mulib_netcdf_native_read(&nc,a,start,count,result,sizeof result)&&!memcmp(data,result,sizeof data));
      assert(mulib_netcdf_native_variable(&nc,"b",&b,&v)&&v.bytes==sizeof byte_data);
      assert(mulib_netcdf_native_read(&nc,b,start,count,byte_result,sizeof byte_result)&&!memcmp(byte_data,byte_result,sizeof byte_data));
      assert(mulib_netcdf_native_close(&nc));
    }
  puts("native HDF5/NetCDF tests passed");
  return 0;
}
