#include <edir/edir.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if(!(x)) {fprintf(stderr,"EDIR C ABI check failed at %d: %s\n",__LINE__,#x);return 1;} } while(0)

static const char fixture[]=
"{\"version\":1,\"name\":\"fixture\",\"architecture\":\"test\",\"byte_order\":\"little\",\"max_bytes\":16,"
"\"modes\":[\"default\"],\"default_mode\":\"default\","
"\"features\":[{\"name\":\"feature_x\"},{\"name\":\"feature_y\",\"implies\":[\"feature_x\"]}],"
"\"default_features\":[\"feature_y\"],"
"\"registers\":[{\"name\":\"r0\",\"bank\":\"gpr\",\"encoding\":\"0\",\"bits\":8,\"aliases\":[\"zero\"]}],"
"\"forms\":["
"{\"id\":\"a\",\"mnemonic\":\"a\",\"fixed\":\"a0\",\"mask\":\"f0\",\"requires_features\":[\"feature_x\"],"
"\"operands\":[{\"name\":\"x\",\"kind\":\"immediate\",\"encoding\":\"bits\",\"width\":4,\"excluded\":[\"15\"],\"slices\":[{\"wire_bit\":0,\"width\":4,\"value_bit\":0}]}]},"
"{\"id\":\"b\",\"mnemonic\":\"b\",\"fixed\":\"b0\",\"mask\":\"ff\","
"\"operands\":[{\"name\":\"x\",\"kind\":\"immediate\",\"encoding\":\"uleb\",\"width\":64}]},"
"{\"id\":\"branch\",\"mnemonic\":\"branch\",\"fixed\":\"d0\",\"mask\":\"f0\","
"\"operands\":[{\"name\":\"offset\",\"kind\":\"relative\",\"encoding\":\"bits\",\"width\":4,\"is_signed\":true,\"scale\":\"2\","
"\"slices\":[{\"wire_bit\":0,\"width\":4,\"value_bit\":0}],"
"\"relocation\":{\"kind\":\"test_rel\",\"pc_relative\":true,\"use_instruction_end\":true,\"pc_bias\":0}}]},"
"{\"id\":\"short\",\"mnemonic\":\"short\",\"fixed\":\"c0\",\"mask\":\"ff\"},"
"{\"id\":\"long\",\"mnemonic\":\"long\",\"fixed\":\"c0c1\",\"mask\":\"ffff\",\"priority\":1}"
"]}";

static const char padded_fixture[]=
"{\"version\":1,\"name\":\"padded\",\"architecture\":\"test\",\"max_bytes\":8,"
"\"forms\":[{\"id\":\"b\",\"mnemonic\":\"b\",\"fixed\":\"b0\",\"mask\":\"ff\","
"\"operands\":[{\"name\":\"x\",\"encoding\":\"uleb\",\"width\":32,\"leb_policy\":\"padded\"}]}]}";
static const char classified_fixture[]=
"{\"version\":1,\"name\":\"classified\",\"architecture\":\"test\",\"max_bytes\":8,"
"\"length_rules\":[{\"fixed\":\"a0\",\"mask\":\"ff\",\"length\":1},{\"fixed\":\"b0\",\"mask\":\"ff\",\"length\":0}],"
"\"forms\":[{\"id\":\"fixed\",\"mnemonic\":\"fixed\",\"fixed\":\"a0\",\"mask\":\"ff\"}]}";

int main(void) {
    edir_profile *profile=NULL,*copy=NULL,*preserved=NULL,*derived=NULL;
    edir_codec *codec=NULL,*disabled=NULL,*bad_codec=NULL;
    edir_encoding *enc=NULL,*other=NULL,*symbolic=NULL;
    edir_instruction *ins=NULL,*tail=NULL,*look=NULL;
    edir_error error;
    edir_profile_info pi;
    edir_feature_info fi;
    edir_register_info ri;
    edir_form_info form;
    edir_operand_info op;
    edir_slice slice;
    edir_instruction_info ii;
    edir_fixup_info fix;
    uint8_t bytes[8]={0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    size_t required=0;
    uint64_t value=7,decoded=0;
    const uint8_t *fixed=NULL,*mask=NULL;
    const uint8_t partial[]={0xb0,0x80};
    const uint8_t complete[]={0xb0,0x80,0x01,0xa1};
    const edir_binding symbol={EDIR_SYMBOL,0,"target",-2};
    const edir_binding bad_binding={(edir_binding_kind)255,0,NULL,0};
    const uint8_t short_bytes[]={0xc0,0x00};
    const char overlay[]="{\"version\":1,\"name\":\"derived\",\"remove_forms\":[\"a\"]}";

    CHECK(edir_abi_version()==EDIR_ABI_VERSION);
    CHECK(strcmp(edir_status_string(EDIR_NEED_MORE),"need_more")==0);
    CHECK(strcmp(edir_status_string((edir_status)255),"unknown_status")==0);
    CHECK(edir_profile_load(fixture,sizeof fixture-1,EDIR_FORMAT_AUTO,&profile,&error)==EDIR_OK);
    CHECK(profile&&error.code==EDIR_OK);
    CHECK(edir_profile_get_info(profile,&pi)==EDIR_OK);
    CHECK(pi.version==1&&pi.form_count==5&&pi.feature_count==2&&pi.register_count==1);
    CHECK(!strcmp(pi.name,"fixture")&&!strcmp(edir_profile_mode(profile,0),"default"));
    CHECK(!strcmp(edir_profile_default_feature(profile,0),"feature_y"));
    CHECK(edir_profile_feature(profile,1,&fi)==EDIR_OK&&fi.implies_count==1);
    CHECK(!strcmp(edir_profile_feature_implies(profile,1,0),"feature_x"));
    CHECK(edir_profile_register(profile,0,&ri)==EDIR_OK&&ri.encoding==0);
    CHECK(!strcmp(edir_profile_register_alias(profile,0,0),"zero"));
    CHECK(edir_profile_form(profile,0,&form)==EDIR_OK&&form.prefix_size==1&&form.operand_count==1);
    CHECK(!strcmp(edir_profile_form_requires_feature(profile,0,0),"feature_x"));
    CHECK(edir_profile_form_prefix(profile,0,&fixed,&mask,&required)==EDIR_OK);
    CHECK(required==1&&fixed[0]==0xa0&&mask[0]==0xf0);
    CHECK(edir_profile_operand(profile,0,0,&op)==EDIR_OK&&op.width==4&&op.excluded_count==1);
    CHECK(edir_profile_operand_excluded(profile,0,0,0,&decoded)==EDIR_OK&&decoded==15);
    CHECK(edir_profile_operand_slice(profile,0,0,0,&slice)==EDIR_OK&&slice.width==4&&slice.wire_bit==0);
    CHECK(edir_profile_form(profile,100,&form)==EDIR_NOT_FOUND);
    CHECK(edir_profile_derive(profile,overlay,sizeof overlay-1,&derived,&error)==EDIR_OK);
    CHECK(edir_profile_get_info(derived,&pi)==EDIR_OK&&pi.form_count==4&&!strcmp(pi.name,"derived"));
    edir_profile_free(derived);derived=NULL;

    preserved=profile;
    CHECK(edir_profile_load(fixture,sizeof fixture-1,(edir_format)255,&preserved,&error)==EDIR_INVALID);
    CHECK(preserved==profile&&error.code==EDIR_INVALID);
    required=123;
    CHECK(edir_profile_save(profile,(edir_format)255,NULL,0,&required,&error)==EDIR_INVALID);
    CHECK(required==123);
    CHECK(edir_profile_load("not JSON",8,EDIR_FORMAT_JSON,&preserved,&error)==EDIR_BAD_PROFILE);
    CHECK(preserved==profile&&error.code==EDIR_BAD_PROFILE&&error.message[0]);
    CHECK(edir_profile_save(profile,EDIR_FORMAT_BINARY,NULL,0,&required,&error)==EDIR_LIMIT&&required>8);
    {
        uint8_t *serialized=(uint8_t*)malloc(required);size_t actual=0;
        CHECK(serialized!=NULL);
        memset(serialized,0x55,required);
        CHECK(edir_profile_save(profile,EDIR_FORMAT_BINARY,serialized,required-1,&actual,&error)==EDIR_LIMIT);
        CHECK(actual==required&&serialized[0]==0x55);
        CHECK(edir_profile_save(profile,EDIR_FORMAT_BINARY,serialized,required,&actual,&error)==EDIR_OK);
        CHECK(actual==required&&!memcmp(serialized,"EDIR\r\n\x1a\n",8));
        CHECK(edir_profile_load(serialized,actual,EDIR_FORMAT_AUTO,&copy,&error)==EDIR_OK);
        serialized[actual-1]^=1;
        CHECK(edir_profile_load(serialized,actual,EDIR_FORMAT_BINARY,&preserved,&error)==EDIR_BAD_PROFILE);
        CHECK(preserved==profile);
        free(serialized);
    }
    CHECK(edir_codec_create(profile,NULL,NULL,0,1,&codec,&error)==EDIR_OK);
    CHECK(!strcmp(edir_codec_mode(codec),"default")&&edir_codec_feature_count(codec)==2);
    CHECK(edir_codec_create(copy,NULL,NULL,0,0,&disabled,&error)==EDIR_OK);
    CHECK(edir_codec_create(profile,"not-a-mode",NULL,0,1,&bad_codec,&error)==EDIR_BAD_PROFILE&&bad_codec==NULL);
    edir_profile_free(profile);profile=NULL;edir_profile_free(copy);copy=NULL;

    CHECK(edir_encode(codec,"a",&value,1,&enc,&error)==EDIR_OK);
    CHECK(edir_encoding_bytes(enc,NULL,0,&required,&error)==EDIR_LIMIT&&required==1);
    CHECK(edir_encoding_bytes(enc,bytes,0,&required,&error)==EDIR_LIMIT&&bytes[0]==0x55);
    CHECK(edir_encoding_bytes(enc,bytes,sizeof bytes,&required,&error)==EDIR_OK);
    CHECK(required==1&&bytes[0]==0xa7&&bytes[1]==0x55);
    CHECK(!strcmp(edir_encoding_form_id(enc),"a")&&edir_encoding_fixup_count(enc)==0);
    other=enc;value=15;
    CHECK(edir_encode(codec,"a",&value,1,&other,&error)!=EDIR_OK&&other==enc);
    value=7;
    CHECK(edir_encode(disabled,"a",&value,1,&other,&error)==EDIR_UNSUPPORTED&&other==enc);
    CHECK(edir_decode(codec,bytes,1,&ins,&required,&error)==EDIR_OK);
    CHECK(edir_instruction_get_info(ins,&ii)==EDIR_OK&&ii.consumed==1&&ii.operand_count==1);
    CHECK(!strcmp(ii.form_id,"a")&&edir_instruction_operand(ins,0,&decoded)==EDIR_OK&&decoded==7);
    CHECK(edir_instruction_bytes(ins,bytes+1,0,&required,&error)==EDIR_LIMIT&&bytes[1]==0x55);
    other=NULL;
    CHECK(edir_encode_exact(codec,ins,&other,&error)==EDIR_OK);
    CHECK(edir_encoding_bytes(other,bytes+1,1,&required,&error)==EDIR_OK&&bytes[1]==0xa7);
    edir_encoding_free(other);other=NULL;
    CHECK(edir_encode_exact(disabled,ins,&other,&error)!=EDIR_OK&&other==NULL);
    other=NULL;
    CHECK(edir_encode_mnemonic(codec,"a",&value,1,&other,&error)==EDIR_OK);
    edir_encoding_free(other);other=NULL;

    tail=ins;required=0;
    CHECK(edir_decode(codec,partial,sizeof partial,&tail,&required,&error)==EDIR_NEED_MORE);
    CHECK(tail==ins&&required>=3);
    tail=NULL;CHECK(edir_decode(codec,complete,sizeof complete,&tail,NULL,&error)==EDIR_OK);
    CHECK(edir_instruction_get_info(tail,&ii)==EDIR_OK&&ii.consumed==3);
    CHECK(edir_instruction_operand(tail,0,&decoded)==EDIR_OK&&decoded==128);
    CHECK(edir_decode(codec,short_bytes,1,&look,&required,&error)==EDIR_NEED_MORE&&look==NULL);
    CHECK(edir_decode(codec,short_bytes,2,&look,&required,&error)==EDIR_OK);
    CHECK(edir_instruction_get_info(look,&ii)==EDIR_OK&&ii.consumed==1&&ii.lookahead_size==1);
    CHECK(!strcmp(ii.form_id,"short"));
    CHECK(edir_instruction_lookahead(look,bytes+2,1,&required,&error)==EDIR_OK&&required==1&&bytes[2]==0);
    CHECK(edir_encode_exact(codec,look,&other,&error)==EDIR_OK);
    CHECK(edir_encoding_bytes(other,bytes+3,1,&required,&error)==EDIR_OK&&required==1&&bytes[3]==0xc0);
    edir_encoding_free(other);other=NULL;
    edir_instruction_free(look);look=NULL;
    CHECK(edir_encode_symbolic(codec,"branch",&symbol,1,&symbolic,&error)==EDIR_OK);
    other=symbolic;
    CHECK(edir_encode_symbolic(codec,"branch",&bad_binding,1,&other,&error)==EDIR_BAD_OPERANDS);
    CHECK(other==symbolic);
    CHECK(edir_encoding_fixup_count(symbolic)==1);
    CHECK(edir_encoding_fixup(symbolic,0,&fix)==EDIR_OK);
    CHECK(!strcmp(fix.symbol,"target")&&!strcmp(fix.kind,"test_rel")&&fix.addend==-2&&fix.pc_relative&&fix.scale==2);
    CHECK(edir_encoding_fixup_slice(symbolic,0,0,&slice)==EDIR_OK&&slice.width==4);

    {
        const edir_symbol_address symbols[]={{"target",105}};
        const edir_symbol_address duplicates[]={{"target",105},{"target",107}};
        const edir_symbol_address bad_address[]={{"target",106}};
        edir_encoding *resolved=NULL;
        CHECK(edir_resolve_fixups(codec,symbolic,100,symbols,1,&resolved,&error)==EDIR_OK);
        CHECK(edir_encoding_fixup_count(resolved)==0);
        CHECK(edir_encoding_bytes(resolved,bytes,sizeof bytes,&required,&error)==EDIR_OK);
        /* S+A-(PC+length) = 105-2-101 = 2 => raw=1. */
        CHECK(required==1&&bytes[0]==0xd1);
        CHECK(edir_resolve_fixups(codec,symbolic,100,NULL,0,&resolved,&error)==EDIR_NOT_FOUND);
        CHECK(edir_resolve_fixups(codec,symbolic,100,duplicates,2,&resolved,&error)==EDIR_BAD_OPERANDS);
        CHECK(edir_resolve_fixups(codec,symbolic,100,bad_address,1,&resolved,&error)==EDIR_BAD_OPERANDS);
        CHECK(edir_encoding_fixup_count(resolved)==0&&edir_encoding_fixup_count(symbolic)==1);
        edir_encoding_free(resolved);
    }
    {
        edir_stream_decoder *stream=NULL;
        edir_instruction *item=NULL;
        uint64_t offset=0;
        int truncated=-1;
        CHECK(edir_stream_decoder_create(codec,15,100,&stream,&error)==EDIR_INVALID&&stream==NULL);
        CHECK(edir_stream_decoder_create(codec,16,100,&stream,&error)==EDIR_OK);
        CHECK(edir_stream_decoder_feed(stream,partial,sizeof partial,&error)==EDIR_OK);
        CHECK(edir_stream_decoder_take(stream,&item,&offset,&required,&truncated,&error)==EDIR_NEED_MORE);
        CHECK(item==NULL&&offset==0&&required>=3&&truncated==0);
        CHECK(edir_stream_decoder_set_context(stream,NULL,NULL,0,1,&error)==EDIR_INVALID);
        CHECK(edir_stream_decoder_feed(stream,complete+2,2,&error)==EDIR_OK);
        CHECK(edir_stream_decoder_take(stream,&item,&offset,&required,&truncated,&error)==EDIR_OK&&offset==100);
        CHECK(edir_instruction_get_info(item,&ii)==EDIR_OK&&ii.consumed==3);
        CHECK(edir_stream_decoder_offset(stream)==103&&edir_stream_decoder_buffered(stream)==1);
        CHECK(edir_stream_decoder_discard(stream,2,&error)==EDIR_BAD_OPERANDS);
        CHECK(edir_stream_decoder_discard(stream,1,&error)==EDIR_OK);
        CHECK(edir_stream_decoder_set_context(stream,NULL,NULL,0,1,&error)==EDIR_OK);
        CHECK(edir_stream_decoder_feed(stream,partial,sizeof partial,&error)==EDIR_OK);
        edir_stream_decoder_finish(stream);
        CHECK(edir_stream_decoder_feed(stream,NULL,0,&error)==EDIR_INVALID);
        CHECK(edir_stream_decoder_take(stream,&item,&offset,&required,&truncated,&error)==EDIR_NEED_MORE);
        CHECK(item!=NULL&&truncated==1&&edir_stream_decoder_offset(stream)==104);
        CHECK(edir_stream_decoder_discard(stream,2,&error)==EDIR_OK);
        CHECK(edir_stream_decoder_take(stream,&item,&offset,&required,&truncated,&error)==EDIR_NOT_FOUND);
        edir_stream_decoder_free(stream);
        CHECK(edir_instruction_get_info(item,&ii)==EDIR_OK&&ii.consumed==3);
        edir_instruction_free(item);
    }
    {
        edir_profile *special=NULL;
        edir_codec *padded=NULL;
        edir_instruction *item=NULL;
        edir_encoding *padded_encoding=NULL,*canonical_encoding=NULL;
        edir_leb_policy policy=EDIR_LEB_CANONICAL;
        uint16_t length=0;
        const uint8_t padded_bytes[]={0xb0,0x83,0x00};
        CHECK(edir_profile_load(padded_fixture,sizeof padded_fixture-1,EDIR_FORMAT_JSON,&special,&error)==EDIR_OK);
        CHECK(edir_profile_operand_leb_policy(special,0,0,&policy)==EDIR_OK&&policy==EDIR_LEB_PADDED);
        CHECK(edir_profile_length_rule_count(special)==0);
        CHECK(edir_codec_create(special,NULL,NULL,0,1,&padded,&error)==EDIR_OK);
        edir_profile_free(special);special=NULL;
        CHECK(edir_decode(padded,padded_bytes,sizeof padded_bytes,&item,NULL,&error)==EDIR_OK);
        CHECK(edir_encode_exact(padded,item,&padded_encoding,&error)==EDIR_OK);
        CHECK(edir_encoding_bytes(padded_encoding,bytes,sizeof bytes,&required,&error)==EDIR_OK&&required==3);
        CHECK(memcmp(bytes,padded_bytes,3)==0);
        CHECK(edir_encode_canonical(padded,item,&canonical_encoding,&error)==EDIR_OK);
        CHECK(edir_encoding_bytes(canonical_encoding,bytes,sizeof bytes,&required,&error)==EDIR_OK&&required==2);
        CHECK(bytes[0]==0xb0&&bytes[1]==3);
        edir_instruction_free(item);edir_encoding_free(padded_encoding);edir_encoding_free(canonical_encoding);edir_codec_free(padded);
        CHECK(edir_profile_load(classified_fixture,sizeof classified_fixture-1,EDIR_FORMAT_JSON,&special,&error)==EDIR_OK);
        CHECK(edir_profile_length_rule_count(special)==2);
        CHECK(edir_profile_length_rule(special,0,&fixed,&mask,&required,&length)==EDIR_OK);
        CHECK(required==1&&fixed[0]==0xa0&&mask[0]==0xff&&length==1);
        CHECK(edir_profile_length_rule(special,1,&fixed,&mask,&required,&length)==EDIR_OK&&length==0);
        CHECK(edir_profile_length_rule(special,2,&fixed,&mask,&required,&length)==EDIR_NOT_FOUND&&length==0);
        edir_profile_free(special);
    }
    edir_instruction_free(ins);edir_instruction_free(tail);edir_encoding_free(enc);
    edir_encoding_free(symbolic);edir_codec_free(codec);edir_codec_free(disabled);
    edir_profile_free(NULL);edir_codec_free(NULL);edir_encoding_free(NULL);edir_instruction_free(NULL);
    puts("EDIR C ABI regression passed");return 0;
}
