local function plan(site,procedures)
  assert(site.op=="Serve","expected HTTP Serve")
  local host=site.a.host or "127.0.0.1"
  local port=site.a.port or 8080
  assert(port>=1 and port<=65535,"port must be 1..65535")
  local root
  local routes={}
  for _,form in ipairs(site.kids) do
    assert(form.module==site.module and #form.kids==0,"expected an HTTP route or static root")
    if form.op=="Static" then
      assert(not root and form.raw:match("%S"),"expected one nonempty static root")
      root=form.raw
    else
      assert(form.op=="Route","unexpected HTTP form "..form.op)
      local path=assert(form.a.path,"route requires path")
      local method=form.a.method or "GET"
      local status=form.a.status or 200
      assert(status>=200 and status<=599,"route status must be 200..599")
      local input=form.a.input or "body"
      assert(input=="body" or input=="target","expected body or target route input")
      local procedure
      if form.a.handler then
        procedure=assert(procedures[form.a.handler],"unknown route handler "..form.a.handler)
        assert(form.raw=="","handler route cannot have an inline body")
        assert(procedure.document or procedure.resulttype=="String","route handler must return String or Document")
      end
      routes[#routes+1]={method=method,path=path,status=status,type=form.a.type or
        "text/html; charset=utf-8",body=form.raw,input=input,handler=procedure}
    end
  end
  assert(root or #routes>0,"Serve needs a route or static root")
  return function(checking,globals)
    local handlers={}
    for _,route in ipairs(routes) do
      local handler
      if route.handler then
        handler=function(input)
          local result=route.handler.call(input,globals)
          if route.handler.document then return markup_html(result) end
          return result
        end
        handlers[#handlers+1]=handler
      end
      tilly_http_route(route.method,route.path,route.type,route.status,route.body,handler,route.input)
    end
    if not checking then tilly_http_serve(host,port,root or "",handlers) end
  end
end
return {
  forms={Serve=true,Route=true,Static=true}, bodies={Serve=true},
  raw={Route=true,Static=true}, website=plan,
  options={Serve={host="string",port="number"},
           Route={method="string",path="string",status="number",type="string",handler="string",input="string"}}
}
