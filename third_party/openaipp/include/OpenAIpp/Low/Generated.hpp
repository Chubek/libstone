/// @file OpenAIpp/Low/Generated.hpp
/// @brief Generated endpoint metadata. Do not hand-edit.
/// Regenerate with: python3 tools/generate_endpoints.py
#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace openapipp::low::generated
{
inline constexpr std::string_view openapi_version = "3.1.0";
inline constexpr std::string_view api_version = "2.3.0";

struct Endpoint
{
  std::string_view operation_id;
  std::string_view method;
  std::string_view path;
  std::string_view query;
  std::string_view identifier;
  bool deprecated = false;
  std::string_view parameters;
  std::string_view request_schema;
  std::string_view response_schema;
};

inline constexpr std::array<Endpoint, 388> endpoints{{
  Endpoint{ "Addanexternalkeyconfigforanorganization", "POST", "/organization/external_keys", "", "addanexternalkeyconfigforanorganization", false, "", "V1OrganizationExternalKeysPostRequest", "ExternalKeyResource" },
  Endpoint{ "CancelChatSessionMethod", "POST", "/chatkit/sessions/{session_id}/cancel", "", "cancel_chat_session_method", false, "session_id:path", "", "ChatSessionResource" },
  Endpoint{ "Compactconversation", "POST", "/responses/compact", "", "compactconversation", false, "", "CompactResponseMethodPublicBody", "CompactResource" },
  Endpoint{ "CreateChatSessionMethod", "POST", "/chatkit/sessions", "", "create_chat_session_method", false, "", "CreateChatSessionBody", "ChatSessionResource" },
  Endpoint{ "CreateContainer", "POST", "/containers", "", "create_container", false, "", "CreateContainerBody", "ContainerResource" },
  Endpoint{ "CreateContainerFile", "POST", "/containers/{container_id}/files", "", "create_container_file", false, "container_id:path", "CreateContainerFileBody", "ContainerFileResource" },
  Endpoint{ "CreatePlatformworkloadidentityfederationrule", "POST", "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules", "", "create_platformworkloadidentityfederationrule", false, "workload_identity_provider_id:path", "CreatePlatformWorkloadIdentityFederationRuleBody", "PlatformFederationRule" },
  Endpoint{ "CreatePlatformworkloadidentityprovider", "POST", "/organization/workload_identity_providers", "", "create_platformworkloadidentityprovider", false, "", "CreatePlatformWorkloadIdentityProviderBody", "PlatformProvider" },
  Endpoint{ "CreateSkill", "POST", "/skills", "", "create_skill", false, "", "CreateSkillBody", "SkillResource" },
  Endpoint{ "CreateSkillVersion", "POST", "/skills/{skill_id}/versions", "", "create_skill_version", false, "skill_id:path", "CreateSkillVersionBody", "SkillVersionResource" },
  Endpoint{ "CreateVideoCharacter", "POST", "/videos/characters", "", "create_video_character", true, "", "CreateVideoCharacterBody", "VideoCharacterResource" },
  Endpoint{ "CreateVideoEdit", "POST", "/videos/edits", "", "create_video_edit", true, "", "CreateVideoEditJsonBody", "VideoResource" },
  Endpoint{ "CreateVideoExtend", "POST", "/videos/extensions", "", "create_video_extend", true, "", "CreateVideoExtendJsonBody", "VideoResource" },
  Endpoint{ "CreateVideoRemix", "POST", "/videos/{video_id}/remix", "", "create_video_remix", true, "video_id:path", "CreateVideoRemixBody", "VideoResource" },
  Endpoint{ "CreateWebhookEndpoint", "POST", "/webhook_endpoints", "", "create_webhook_endpoint", false, "", "PublicCreateEndpointBody", "WebhookEndpointWithSecretResource" },
  Endpoint{ "CreateanAPIkeyforaserviceaccount", "POST", "/organization/projects/{project_id}/service_accounts/{service_account_id}/api_keys", "", "createan_ap_ikeyforaserviceaccount", false, "project_id:path,service_account_id:path", "CreateProjectServiceAccountApiKeyBody", "ServiceAccountApiKeyBody" },
  Endpoint{ "Createanexternalstorageconfiguration", "POST", "/organization/external_storage", "", "createanexternalstorageconfiguration", false, "", "CreateExternalStorageBody", "ExternalStorageResponse" },
  Endpoint{ "Createcontentprovenancecheck", "POST", "/content_provenance_checks", "", "createcontentprovenancecheck", false, "", "CreateContentProvenanceBody", "ProvenanceResource" },
  Endpoint{ "DeleteContainer", "DELETE", "/containers/{container_id}", "", "delete_container", false, "container_id:path", "", "object" },
  Endpoint{ "DeleteContainerFile", "DELETE", "/containers/{container_id}/files/{file_id}", "", "delete_container_file", false, "container_id:path,file_id:path", "", "object" },
  Endpoint{ "DeletePlatformworkloadidentityfederationrule", "DELETE", "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules/{workload_identity_federation_rule_id}", "", "delete_platformworkloadidentityfederationrule", false, "workload_identity_provider_id:path,workload_identity_federation_rule_id:path", "", "PlatformFederationRuleDeletedResource" },
  Endpoint{ "DeletePlatformworkloadidentityprovider", "DELETE", "/organization/workload_identity_providers/{workload_identity_provider_id}", "", "delete_platformworkloadidentityprovider", false, "workload_identity_provider_id:path", "", "PlatformProviderDeletedResource" },
  Endpoint{ "DeleteSkill", "DELETE", "/skills/{skill_id}", "", "delete_skill", false, "skill_id:path", "", "DeletedSkillResource" },
  Endpoint{ "DeleteSkillVersion", "DELETE", "/skills/{skill_id}/versions/{version}", "", "delete_skill_version", false, "skill_id:path,version:path", "", "DeletedSkillVersionResource" },
  Endpoint{ "DeleteThreadMethod", "DELETE", "/chatkit/threads/{thread_id}", "", "delete_thread_method", false, "thread_id:path", "", "DeletedThreadResource" },
  Endpoint{ "DeleteVideo", "DELETE", "/videos/{video_id}", "", "delete_video", true, "video_id:path", "", "DeletedVideoResource" },
  Endpoint{ "DeleteWebhookEndpoint", "DELETE", "/webhook_endpoints/{webhook_endpoint_id}", "", "delete_webhook_endpoint", false, "webhook_endpoint_id:path", "", "DeletedWebhookEndpointResource" },
  Endpoint{ "Deleteanexternalkeyconfigfortheuser'sorganization", "DELETE", "/organization/external_keys/{external_key_id}", "", "deleteanexternalkeyconfigfortheuser_sorganization", false, "external_key_id:path", "", "ExternalKeyResource" },
  Endpoint{ "Deleteanexternalstorageconfiguration", "DELETE", "/organization/external_storage/{external_storage_id}", "", "deleteanexternalstorageconfiguration", false, "external_storage_id:path", "", "ExternalStorageDeletedResource" },
  Endpoint{ "Deleteorganizationspendlimit", "DELETE", "/organization/spend_limit", "", "deleteorganizationspendlimit", false, "", "", "OrganizationSpendLimitDeletedResource" },
  Endpoint{ "Deleteprojectspendlimit", "DELETE", "/organization/projects/{project_id}/spend_limit", "", "deleteprojectspendlimit", false, "project_id:path", "", "ProjectSpendLimitDeletedResource" },
  Endpoint{ "GetSkill", "GET", "/skills/{skill_id}", "", "get_skill", false, "skill_id:path", "", "SkillResource" },
  Endpoint{ "GetSkillContent", "GET", "/skills/{skill_id}/content", "", "get_skill_content", false, "skill_id:path", "", "string" },
  Endpoint{ "GetSkillVersion", "GET", "/skills/{skill_id}/versions/{version}", "", "get_skill_version", false, "skill_id:path,version:path", "", "SkillVersionResource" },
  Endpoint{ "GetSkillVersionContent", "GET", "/skills/{skill_id}/versions/{version}/content", "", "get_skill_version_content", false, "skill_id:path,version:path", "", "string" },
  Endpoint{ "GetThreadMethod", "GET", "/chatkit/threads/{thread_id}", "", "get_thread_method", false, "thread_id:path", "", "ThreadResource" },
  Endpoint{ "GetVideo", "GET", "/videos/{video_id}", "", "get_video", true, "video_id:path", "", "VideoResource" },
  Endpoint{ "GetVideoCharacter", "GET", "/videos/characters/{character_id}", "", "get_video_character", true, "character_id:path", "", "VideoCharacterResource" },
  Endpoint{ "Getanexternalstorageconfiguration", "GET", "/organization/external_storage/{external_storage_id}", "", "getanexternalstorageconfiguration", false, "external_storage_id:path", "", "ExternalStorageResponse" },
  Endpoint{ "Getinputtokencounts", "POST", "/responses/input_tokens", "", "getinputtokencounts", false, "", "TokenCountsBody", "TokenCountsResource" },
  Endpoint{ "Getorganizationspendlimit", "GET", "/organization/spend_limit", "", "getorganizationspendlimit", false, "", "", "OrganizationSpendLimitResource" },
  Endpoint{ "Getprojectsafetyalert", "GET", "/safety/alerts/{id}", "", "getprojectsafetyalert", false, "id:path", "", "SafetyAlertResource" },
  Endpoint{ "Getprojectspendlimit", "GET", "/organization/projects/{project_id}/spend_limit", "", "getprojectspendlimit", false, "project_id:path", "", "ProjectSpendLimitResource" },
  Endpoint{ "Getsafetycase", "GET", "/safety/cases/{id}", "", "getsafetycase", false, "id:path", "", "SafetyCaseResource" },
  Endpoint{ "ListContainerFiles", "GET", "/containers/{container_id}/files", "", "list_container_files", false, "container_id:path,limit:query,order:query,after:query", "", "ContainerFileListResource" },
  Endpoint{ "ListContainers", "GET", "/containers", "", "list_containers", false, "limit:query,order:query,after:query,name:query", "", "ContainerListResource" },
  Endpoint{ "ListPlatformworkloadidentityfederationrules", "GET", "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules", "", "list_platformworkloadidentityfederationrules", false, "workload_identity_provider_id:path,limit:query,order:query,after:query,service_account_id:query", "", "PlatformFederationRuleListResource" },
  Endpoint{ "ListPlatformworkloadidentityproviders", "GET", "/organization/workload_identity_providers", "", "list_platformworkloadidentityproviders", false, "limit:query,order:query,after:query", "", "PlatformProviderListResource" },
  Endpoint{ "ListSkillVersions", "GET", "/skills/{skill_id}/versions", "", "list_skill_versions", false, "skill_id:path,limit:query,order:query,after:query", "", "SkillVersionListResource" },
  Endpoint{ "ListSkills", "GET", "/skills", "", "list_skills", false, "limit:query,order:query,after:query", "", "SkillListResource" },
  Endpoint{ "ListThreadItemsMethod", "GET", "/chatkit/threads/{thread_id}/items", "", "list_thread_items_method", false, "thread_id:path,limit:query,order:query,after:query,before:query", "", "ThreadItemListResource" },
  Endpoint{ "ListThreadsMethod", "GET", "/chatkit/threads", "", "list_threads_method", false, "limit:query,order:query,after:query,before:query,user:query", "", "ThreadListResource" },
  Endpoint{ "ListVideos", "GET", "/videos", "", "list_videos", true, "limit:query,order:query,after:query", "", "VideoListResource" },
  Endpoint{ "ListWebhookEndpoints", "GET", "/webhook_endpoints", "", "list_webhook_endpoints", false, "limit:query,after:query", "", "WebhookEndpointListResource" },
  Endpoint{ "ListWebhookEventTypes", "GET", "/webhook_event_types", "", "list_webhook_event_types", false, "", "", "WebhookEventTypeListResource" },
  Endpoint{ "Listexternalstorageconfigurations", "GET", "/organization/external_storage", "", "listexternalstorageconfigurations", false, "project_id:query,after:query,order:query,limit:query", "", "ExternalStorageListResource" },
  Endpoint{ "Listtheexternalkeyconfigsregisteredontheuser'sorganization", "GET", "/organization/external_keys", "", "listtheexternalkeyconfigsregisteredontheuser_sorganization", false, "limit:query,order:query,after:query,purpose:query", "", "ListExternalKeysResource" },
  Endpoint{ "OrganizationDecisionsusage", "GET", "/organization/usage/decisions", "", "organization_decisionsusage", false, "start_time:query,end_time:query,bucket_width:query,limit:query,page:query,project_ids:query,group_by:query,user_ids:query,api_key_ids:query,models:query,batch:query", "", "PublicDecisionsUsageResponseResource" },
  Endpoint{ "RetrieveContainer", "GET", "/containers/{container_id}", "", "retrieve_container", false, "container_id:path", "", "ContainerResource" },
  Endpoint{ "RetrieveContainerFile", "GET", "/containers/{container_id}/files/{file_id}", "", "retrieve_container_file", false, "container_id:path,file_id:path", "", "ContainerFileResource" },
  Endpoint{ "RetrieveContainerFileContent", "GET", "/containers/{container_id}/files/{file_id}/content", "", "retrieve_container_file_content", false, "container_id:path,file_id:path", "", "string" },
  Endpoint{ "RetrievePlatformworkloadidentityfederationrule", "GET", "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules/{workload_identity_federation_rule_id}", "", "retrieve_platformworkloadidentityfederationrule", false, "workload_identity_provider_id:path,workload_identity_federation_rule_id:path", "", "PlatformFederationRule" },
  Endpoint{ "RetrievePlatformworkloadidentityprovider", "GET", "/organization/workload_identity_providers/{workload_identity_provider_id}", "", "retrieve_platformworkloadidentityprovider", false, "workload_identity_provider_id:path", "", "PlatformProvider" },
  Endpoint{ "RetrieveVideoContent", "GET", "/videos/{video_id}/content", "", "retrieve_video_content", true, "video_id:path,variant:query", "", "string" },
  Endpoint{ "RetrieveWebhookEndpoint", "GET", "/webhook_endpoints/{webhook_endpoint_id}", "", "retrieve_webhook_endpoint", false, "webhook_endpoint_id:path", "", "WebhookEndpointBody" },
  Endpoint{ "Retrieveanexternalkeyregistration", "GET", "/organization/external_keys/{external_key_id}", "", "retrieveanexternalkeyregistration", false, "external_key_id:path", "", "ExternalKeyResource" },
  Endpoint{ "Retrieveprojectservicetiersettings", "GET", "/organization/projects/{project_id}/service_tier_settings", "", "retrieveprojectservicetiersettings", false, "project_id:path", "", "ProjectServiceTierSettingsResource" },
  Endpoint{ "RotateWebhookEndpointSigningSecret", "POST", "/webhook_endpoints/{webhook_endpoint_id}/rotate_secret", "", "rotate_webhook_endpoint_signing_secret", false, "webhook_endpoint_id:path", "PublicRotateSecretBody", "WebhookEndpointWithSecretResource" },
  Endpoint{ "TestWebhookEndpoint", "POST", "/webhook_endpoints/{webhook_endpoint_id}/test", "", "test_webhook_endpoint", false, "webhook_endpoint_id:path", "PublicTestEndpointBody", "WebhookEndpointTestResultResource" },
  Endpoint{ "UpdatePlatformworkloadidentityfederationrule", "POST", "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules/{workload_identity_federation_rule_id}", "", "update_platformworkloadidentityfederationrule", false, "workload_identity_provider_id:path,workload_identity_federation_rule_id:path", "UpdatePlatformWorkloadIdentityFederationRuleBody", "PlatformFederationRule" },
  Endpoint{ "UpdatePlatformworkloadidentityprovider", "POST", "/organization/workload_identity_providers/{workload_identity_provider_id}", "", "update_platformworkloadidentityprovider", false, "workload_identity_provider_id:path", "UpdatePlatformWorkloadIdentityProviderBody", "PlatformProvider" },
  Endpoint{ "UpdateSkillDefaultVersion", "POST", "/skills/{skill_id}", "", "update_skill_default_version", false, "skill_id:path", "SetDefaultSkillVersionBody", "SkillResource" },
  Endpoint{ "UpdateWebhookEndpoint", "POST", "/webhook_endpoints/{webhook_endpoint_id}", "", "update_webhook_endpoint", false, "webhook_endpoint_id:path", "PublicUpdateEndpointBody", "WebhookEndpointBody" },
  Endpoint{ "Updateorganizationspendlimit", "POST", "/organization/spend_limit", "", "updateorganizationspendlimit", false, "", "UpdateOrganizationSpendLimitBody", "OrganizationSpendLimitResource" },
  Endpoint{ "Updateprojectservicetiersettings", "POST", "/organization/projects/{project_id}/service_tier_settings", "", "updateprojectservicetiersettings", false, "project_id:path", "UpdateProjectServiceTierSettingsBody", "ProjectServiceTierSettingsResource" },
  Endpoint{ "Updateprojectspendlimit", "POST", "/organization/projects/{project_id}/spend_limit", "", "updateprojectspendlimit", false, "project_id:path", "UpdateProjectSpendLimitBody", "ProjectSpendLimitResource" },
  Endpoint{ "Validateanexternalkeyconfigfortheuser'sorganization", "POST", "/organization/external_keys/{external_key_id}/validate", "", "validateanexternalkeyconfigfortheuser_sorganization", false, "external_key_id:path", "", "ValidateExternalKeyResource" },
  Endpoint{ "Validateanexternalstorageconfiguration", "POST", "/organization/external_storage/{external_storage_id}/validate", "", "validateanexternalstorageconfiguration", false, "external_storage_id:path", "", "ExternalStorageResponse" },
  Endpoint{ "accept-live-session", "POST", "/live/sessions/{session_id}/accept", "", "accept_live_session", false, "session_id:path", "LiveCallAcceptRequest", "" },
  Endpoint{ "accept-realtime-call", "POST", "/realtime/calls/{call_id}/accept", "", "accept_realtime_call", false, "call_id:path", "RealtimeSessionCreateRequestGA", "" },
  Endpoint{ "activateOrganizationCertificates", "POST", "/organization/certificates/activate", "", "activate_organization_certificates", false, "", "ToggleCertificatesRequest", "OrganizationCertificateActivationResponse" },
  Endpoint{ "activateProjectCertificates", "POST", "/organization/projects/{project_id}/certificates/activate", "", "activate_project_certificates", false, "project_id:path", "ToggleCertificatesRequest", "OrganizationProjectCertificateActivationResponse" },
  Endpoint{ "add-group-user", "POST", "/organization/groups/{group_id}/users", "", "add_group_user", false, "group_id:path", "CreateGroupUserBody", "GroupUserAssignment" },
  Endpoint{ "add-project-group", "POST", "/organization/projects/{project_id}/groups", "", "add_project_group", false, "project_id:path", "InviteProjectGroupBody", "ProjectGroup" },
  Endpoint{ "addUploadPart", "POST", "/uploads/{upload_id}/parts", "", "add_upload_part", false, "upload_id:path", "AddUploadPartRequest", "UploadPart" },
  Endpoint{ "admin-api-keys-create", "POST", "/organization/admin_api_keys", "", "admin_api_keys_create", false, "", "object", "AdminApiKeyCreateResponse" },
  Endpoint{ "admin-api-keys-delete", "DELETE", "/organization/admin_api_keys/{key_id}", "", "admin_api_keys_delete", false, "key_id:path", "", "object" },
  Endpoint{ "admin-api-keys-get", "GET", "/organization/admin_api_keys/{key_id}", "", "admin_api_keys_get", false, "key_id:path", "", "AdminApiKey" },
  Endpoint{ "admin-api-keys-list", "GET", "/organization/admin_api_keys", "", "admin_api_keys_list", false, "after:query,order:query,limit:query", "", "ApiKeyList" },
  Endpoint{ "archive-project", "POST", "/organization/projects/{project_id}/archive", "", "archive_project", false, "project_id:path", "", "Project" },
  Endpoint{ "assign-group-role", "POST", "/organization/groups/{group_id}/roles", "", "assign_group_role", false, "group_id:path", "PublicAssignOrganizationGroupRoleBody", "GroupRoleAssignment" },
  Endpoint{ "assign-project-group-role", "POST", "/projects/{project_id}/groups/{group_id}/roles", "", "assign_project_group_role", false, "project_id:path,group_id:path", "PublicAssignOrganizationGroupRoleBody", "GroupRoleAssignment" },
  Endpoint{ "assign-project-user-role", "POST", "/projects/{project_id}/users/{user_id}/roles", "", "assign_project_user_role", false, "project_id:path,user_id:path", "PublicAssignOrganizationGroupRoleBody", "UserRoleAssignment" },
  Endpoint{ "assign-user-role", "POST", "/organization/users/{user_id}/roles", "", "assign_user_role", false, "user_id:path", "PublicAssignOrganizationGroupRoleBody", "UserRoleAssignment" },
  Endpoint{ "beta_Compactconversation", "POST", "/responses/compact", "beta=true", "beta_compactconversation", false, "openai-beta:header", "BetaCompactResponseMethodPublicBody", "BetaCompactResource" },
  Endpoint{ "beta_Getinputtokencounts", "POST", "/responses/input_tokens", "beta=true", "beta_getinputtokencounts", false, "openai-beta:header", "BetaTokenCountsBody", "BetaTokenCountsResource" },
  Endpoint{ "beta_cancelResponse", "POST", "/responses/{response_id}/cancel", "beta=true", "beta_cancel_response", false, "response_id:path,openai-beta:header", "", "BetaResponse" },
  Endpoint{ "beta_createResponse", "POST", "/responses", "beta=true", "beta_create_response", false, "openai-beta:header", "BetaCreateResponse", "BetaResponse" },
  Endpoint{ "beta_deleteResponse", "DELETE", "/responses/{response_id}", "beta=true", "beta_delete_response", false, "response_id:path,openai-beta:header", "", "object" },
  Endpoint{ "beta_getResponse", "GET", "/responses/{response_id}", "beta=true", "beta_get_response", false, "response_id:path,include:query,stream:query,starting_after:query,include_obfuscation:query,openai-beta:header", "", "BetaResponse" },
  Endpoint{ "beta_listInputItems", "GET", "/responses/{response_id}/input_items", "beta=true", "beta_list_input_items", false, "response_id:path,limit:query,order:query,after:query,include:query,openai-beta:header", "", "BetaResponseItemList" },
  Endpoint{ "cancelBatch", "POST", "/batches/{batch_id}/cancel", "", "cancel_batch", false, "batch_id:path", "", "Batch" },
  Endpoint{ "cancelEvalRun", "POST", "/evals/{eval_id}/runs/{run_id}/cancel", "", "cancel_eval_run", true, "eval_id:path,run_id:path", "", "EvalRun" },
  Endpoint{ "cancelFineTuningJob", "POST", "/fine_tuning/jobs/{fine_tuning_job_id}/cancel", "", "cancel_fine_tuning_job", false, "fine_tuning_job_id:path", "", "FineTuningJob" },
  Endpoint{ "cancelResponse", "POST", "/responses/{response_id}/cancel", "", "cancel_response", false, "response_id:path", "", "Response" },
  Endpoint{ "cancelRun", "POST", "/threads/{thread_id}/runs/{run_id}/cancel", "", "cancel_run", false, "thread_id:path,run_id:path", "", "RunObject" },
  Endpoint{ "cancelUpload", "POST", "/uploads/{upload_id}/cancel", "", "cancel_upload", false, "upload_id:path", "", "Upload" },
  Endpoint{ "cancelVectorStoreFileBatch", "POST", "/vector_stores/{vector_store_id}/file_batches/{batch_id}/cancel", "", "cancel_vector_store_file_batch", false, "vector_store_id:path,batch_id:path", "", "VectorStoreFileBatchObject" },
  Endpoint{ "completeUpload", "POST", "/uploads/{upload_id}/complete", "", "complete_upload", false, "upload_id:path", "CompleteUploadRequest", "Upload" },
  Endpoint{ "create-group", "POST", "/organization/groups", "", "create_group", false, "", "CreateGroupBody", "GroupResponse" },
  Endpoint{ "create-live", "POST", "/live/sessions", "", "create_live", false, "", "LiveSessionCreateRequest", "LiveSessionCreateResponse" },
  Endpoint{ "create-organization-spend-alert", "POST", "/organization/spend_alerts", "", "create_organization_spend_alert", false, "", "CreateSpendAlertBody", "OrganizationSpendAlert" },
  Endpoint{ "create-project", "POST", "/organization/projects", "", "create_project", false, "", "ProjectCreateRequest", "Project" },
  Endpoint{ "create-project-role", "POST", "/projects/{project_id}/roles", "", "create_project_role", false, "project_id:path", "PublicCreateOrganizationRoleBody", "Role" },
  Endpoint{ "create-project-service-account", "POST", "/organization/projects/{project_id}/service_accounts", "", "create_project_service_account", false, "project_id:path", "ProjectServiceAccountCreateRequest", "ProjectServiceAccountCreateResponse" },
  Endpoint{ "create-project-spend-alert", "POST", "/organization/projects/{project_id}/spend_alerts", "", "create_project_spend_alert", false, "project_id:path", "CreateSpendAlertBody", "ProjectSpendAlert" },
  Endpoint{ "create-project-user", "POST", "/organization/projects/{project_id}/users", "", "create_project_user", false, "project_id:path", "ProjectUserCreateRequest", "ProjectUser" },
  Endpoint{ "create-realtime-call", "POST", "/realtime/calls", "", "create_realtime_call", false, "", "string", "string" },
  Endpoint{ "create-realtime-client-secret", "POST", "/realtime/client_secrets", "", "create_realtime_client_secret", false, "", "RealtimeCreateClientSecretRequest", "RealtimeCreateClientSecretResponse" },
  Endpoint{ "create-realtime-session", "POST", "/realtime/sessions", "", "create_realtime_session", false, "", "RealtimeSessionCreateRequest", "RealtimeSessionCreateResponse" },
  Endpoint{ "create-realtime-transcription-session", "POST", "/realtime/transcription_sessions", "", "create_realtime_transcription_session", false, "", "RealtimeTranscriptionSessionCreateRequest", "RealtimeTranscriptionSessionCreateResponse" },
  Endpoint{ "create-realtime-translation-client-secret", "POST", "/realtime/translations/client_secrets", "", "create_realtime_translation_client_secret", false, "", "RealtimeTranslationClientSecretCreateRequest", "RealtimeTranslationClientSecretCreateResponse" },
  Endpoint{ "create-role", "POST", "/organization/roles", "", "create_role", false, "", "PublicCreateOrganizationRoleBody", "Role" },
  Endpoint{ "createAgent", "POST", "/agents", "", "create_agent", false, "", "CreateAgentParams", "AgentResource" },
  Endpoint{ "createAgentAutomation", "POST", "/agents/automations", "", "create_agent_automation", false, "", "CreateAutomationParams", "AutomationResource" },
  Endpoint{ "createAgentAutomationInvocation", "POST", "/agents/automations/{automation_id}/invocations", "", "create_agent_automation_invocation", false, "automation_id:path", "", "AutomationInvocationResource" },
  Endpoint{ "createAgentEnvironment", "POST", "/agents/environments", "", "create_agent_environment", false, "Idempotency-Key:header", "CreateAgentEnvironmentParams", "PublicEnvironmentResource" },
  Endpoint{ "createAgentEnvironmentFile", "POST", "/agents/environments/{environment_id}/files", "", "create_agent_environment_file", false, "environment_id:path", "HostedEnvironmentFileParam", "EnvironmentFileResource" },
  Endpoint{ "createAgentEnvironmentTemplate", "POST", "/agents/environments/templates", "", "create_agent_environment_template", false, "", "CreateEnvironmentTemplateParams", "EnvironmentTemplateResource" },
  Endpoint{ "createAgentSession", "POST", "/agents/sessions", "", "create_agent_session", false, "", "CreateAgentSessionParams", "SessionResource" },
  Endpoint{ "createAgentSessionEvents", "POST", "/agents/sessions/{session_id}/events", "", "create_agent_session_events", false, "session_id:path,Idempotency-Key:header", "CreateSessionEventsParams", "" },
  Endpoint{ "createAssistant", "POST", "/assistants", "", "create_assistant", true, "", "CreateAssistantRequest", "AssistantObject" },
  Endpoint{ "createBatch", "POST", "/batches", "", "create_batch", false, "", "CreateBatchRequest", "Batch" },
  Endpoint{ "createChatCompletion", "POST", "/chat/completions", "", "create_chat_completion", false, "", "CreateChatCompletionRequest", "CreateChatCompletionResponse" },
  Endpoint{ "createCompletion", "POST", "/completions", "", "create_completion", false, "", "CreateCompletionRequest", "CreateCompletionResponse" },
  Endpoint{ "createConversation", "POST", "/conversations", "", "create_conversation", false, "", "CreateConversationBody", "ConversationResource" },
  Endpoint{ "createConversationItems", "POST", "/conversations/{conversation_id}/items", "", "create_conversation_items", false, "conversation_id:path,include:query", "", "ConversationItemList" },
  Endpoint{ "createDecision", "POST", "/decisions", "", "create_decision", false, "", "DecisionRequest", "DecisionResponse" },
  Endpoint{ "createEmbedding", "POST", "/embeddings", "", "create_embedding", false, "", "CreateEmbeddingRequest", "CreateEmbeddingResponse" },
  Endpoint{ "createEval", "POST", "/evals", "", "create_eval", true, "", "CreateEvalRequest", "Eval" },
  Endpoint{ "createEvalRun", "POST", "/evals/{eval_id}/runs", "", "create_eval_run", true, "eval_id:path", "CreateEvalRunRequest", "EvalRun" },
  Endpoint{ "createFile", "POST", "/files", "", "create_file", false, "", "CreateFileRequest", "OpenAIFile" },
  Endpoint{ "createFineTuningCheckpointPermission", "POST", "/fine_tuning/checkpoints/{fine_tuned_model_checkpoint}/permissions", "", "create_fine_tuning_checkpoint_permission", false, "fine_tuned_model_checkpoint:path", "CreateFineTuningCheckpointPermissionRequest", "ListFineTuningCheckpointPermissionResponse" },
  Endpoint{ "createFineTuningJob", "POST", "/fine_tuning/jobs", "", "create_fine_tuning_job", false, "", "CreateFineTuningJobRequest", "FineTuningJob" },
  Endpoint{ "createImage", "POST", "/images/generations", "", "create_image", false, "", "CreateImageRequest", "ImagesResponse" },
  Endpoint{ "createImageEdit", "POST", "/images/edits", "", "create_image_edit", false, "", "EditImageBodyJsonParam", "ImagesResponse" },
  Endpoint{ "createImageVariation", "POST", "/images/variations", "", "create_image_variation", true, "", "CreateImageVariationRequest", "ImagesResponse" },
  Endpoint{ "createMessage", "POST", "/threads/{thread_id}/messages", "", "create_message", false, "thread_id:path", "CreateMessageRequest", "MessageObject" },
  Endpoint{ "createModeration", "POST", "/moderations", "", "create_moderation", false, "", "CreateModerationRequest", "" },
  Endpoint{ "createResponse", "POST", "/responses", "", "create_response", false, "", "CreateResponse", "Response" },
  Endpoint{ "createRun", "POST", "/threads/{thread_id}/runs", "", "create_run", false, "thread_id:path,include[]:query", "CreateRunRequest", "RunObject" },
  Endpoint{ "createSpeech", "POST", "/audio/speech", "", "create_speech", false, "", "CreateSpeechRequest", "string" },
  Endpoint{ "createThread", "POST", "/threads", "", "create_thread", false, "", "CreateThreadRequest", "ThreadObject" },
  Endpoint{ "createThreadAndRun", "POST", "/threads/runs", "", "create_thread_and_run", false, "", "CreateThreadAndRunRequest", "RunObject" },
  Endpoint{ "createTranscription", "POST", "/audio/transcriptions", "", "create_transcription", false, "", "CreateTranscriptionRequest", "CreateTranscriptionResponseStreamEvent" },
  Endpoint{ "createTranslation", "POST", "/audio/translations", "", "create_translation", true, "", "CreateTranslationRequest", "string" },
  Endpoint{ "createUpload", "POST", "/uploads", "", "create_upload", false, "", "CreateUploadRequest", "Upload" },
  Endpoint{ "createVault", "POST", "/vaults", "", "create_vault", false, "", "CreateVaultParams", "VaultResource" },
  Endpoint{ "createVaultCredential", "POST", "/vaults/{vault_id}/credentials", "", "create_vault_credential", false, "vault_id:path", "CreateVaultCredentialParams", "VaultCredentialResource" },
  Endpoint{ "createVectorStore", "POST", "/vector_stores", "", "create_vector_store", false, "", "CreateVectorStoreRequest", "VectorStoreObject" },
  Endpoint{ "createVectorStoreFile", "POST", "/vector_stores/{vector_store_id}/files", "", "create_vector_store_file", false, "vector_store_id:path", "CreateVectorStoreFileRequest", "VectorStoreFileObject" },
  Endpoint{ "createVectorStoreFileBatch", "POST", "/vector_stores/{vector_store_id}/file_batches", "", "create_vector_store_file_batch", false, "vector_store_id:path", "CreateVectorStoreFileBatchRequest", "VectorStoreFileBatchObject" },
  Endpoint{ "createVideo", "POST", "/videos", "", "create_video", true, "", "CreateVideoJsonBody", "VideoResource" },
  Endpoint{ "createVoice", "POST", "/audio/voices", "", "create_voice", false, "", "CreateVoicePromptRequest", "VoiceResource" },
  Endpoint{ "createVoiceConsent", "POST", "/audio/voice_consents", "", "create_voice_consent", false, "", "CreateVoiceConsentRequest", "VoiceConsentResource" },
  Endpoint{ "deactivateOrganizationCertificates", "POST", "/organization/certificates/deactivate", "", "deactivate_organization_certificates", false, "", "ToggleCertificatesRequest", "OrganizationCertificateDeactivationResponse" },
  Endpoint{ "deactivateProjectCertificates", "POST", "/organization/projects/{project_id}/certificates/deactivate", "", "deactivate_project_certificates", false, "project_id:path", "ToggleCertificatesRequest", "OrganizationProjectCertificateDeactivationResponse" },
  Endpoint{ "delete-group", "DELETE", "/organization/groups/{group_id}", "", "delete_group", false, "group_id:path", "", "GroupDeletedResource" },
  Endpoint{ "delete-invite", "DELETE", "/organization/invites/{invite_id}", "", "delete_invite", false, "invite_id:path", "", "InviteDeleteResponse" },
  Endpoint{ "delete-organization-spend-alert", "DELETE", "/organization/spend_alerts/{alert_id}", "", "delete_organization_spend_alert", false, "alert_id:path", "", "OrganizationSpendAlertDeletedResource" },
  Endpoint{ "delete-project-api-key", "DELETE", "/organization/projects/{project_id}/api_keys/{api_key_id}", "", "delete_project_api_key", false, "project_id:path,api_key_id:path", "", "ProjectApiKeyDeleteResponse" },
  Endpoint{ "delete-project-model-permissions", "DELETE", "/organization/projects/{project_id}/model_permissions", "", "delete_project_model_permissions", false, "project_id:path", "", "ProjectModelPermissionsDeleteResponse" },
  Endpoint{ "delete-project-role", "DELETE", "/projects/{project_id}/roles/{role_id}", "", "delete_project_role", false, "project_id:path,role_id:path", "", "RoleDeletedResource" },
  Endpoint{ "delete-project-service-account", "DELETE", "/organization/projects/{project_id}/service_accounts/{service_account_id}", "", "delete_project_service_account", false, "project_id:path,service_account_id:path", "", "ProjectServiceAccountDeleteResponse" },
  Endpoint{ "delete-project-spend-alert", "DELETE", "/organization/projects/{project_id}/spend_alerts/{alert_id}", "", "delete_project_spend_alert", false, "project_id:path,alert_id:path", "", "ProjectSpendAlertDeletedResource" },
  Endpoint{ "delete-project-user", "DELETE", "/organization/projects/{project_id}/users/{user_id}", "", "delete_project_user", false, "project_id:path,user_id:path", "", "ProjectUserDeleteResponse" },
  Endpoint{ "delete-role", "DELETE", "/organization/roles/{role_id}", "", "delete_role", false, "role_id:path", "", "RoleDeletedResource" },
  Endpoint{ "delete-user", "DELETE", "/organization/users/{user_id}", "", "delete_user", false, "user_id:path", "", "UserDeleteResponse" },
  Endpoint{ "deleteAgent", "DELETE", "/agents/{agent_id}", "", "delete_agent", false, "agent_id:path", "", "DeletedAgentResource" },
  Endpoint{ "deleteAgentAutomation", "DELETE", "/agents/automations/{automation_id}", "", "delete_agent_automation", false, "automation_id:path", "", "DeletedAutomationResource" },
  Endpoint{ "deleteAgentEnvironmentTemplate", "DELETE", "/agents/environments/templates/{environment_template_id}", "", "delete_agent_environment_template", false, "environment_template_id:path", "", "DeletedEnvironmentTemplateResource" },
  Endpoint{ "deleteAgentSession", "DELETE", "/agents/sessions/{session_id}", "", "delete_agent_session", false, "session_id:path", "", "DeletedSessionResource" },
  Endpoint{ "deleteAgentSessionArtifact", "DELETE", "/agents/sessions/{session_id}/artifacts/{artifact_id}", "", "delete_agent_session_artifact", false, "session_id:path,artifact_id:path", "", "DeletedSessionArtifactResource" },
  Endpoint{ "deleteAssistant", "DELETE", "/assistants/{assistant_id}", "", "delete_assistant", true, "assistant_id:path", "", "DeleteAssistantResponse" },
  Endpoint{ "deleteCertificate", "DELETE", "/organization/certificates/{certificate_id}", "", "delete_certificate", false, "certificate_id:path", "", "DeleteCertificateResponse" },
  Endpoint{ "deleteChatCompletion", "DELETE", "/chat/completions/{completion_id}", "", "delete_chat_completion", false, "completion_id:path", "", "ChatCompletionDeleted" },
  Endpoint{ "deleteConversation", "DELETE", "/conversations/{conversation_id}", "", "delete_conversation", false, "conversation_id:path", "", "DeletedConversationResource" },
  Endpoint{ "deleteConversationItem", "DELETE", "/conversations/{conversation_id}/items/{item_id}", "", "delete_conversation_item", false, "conversation_id:path,item_id:path", "", "ConversationResource" },
  Endpoint{ "deleteEval", "DELETE", "/evals/{eval_id}", "", "delete_eval", true, "eval_id:path", "", "object" },
  Endpoint{ "deleteEvalRun", "DELETE", "/evals/{eval_id}/runs/{run_id}", "", "delete_eval_run", true, "eval_id:path,run_id:path", "", "object" },
  Endpoint{ "deleteFile", "DELETE", "/files/{file_id}", "", "delete_file", false, "file_id:path", "", "DeleteFileResponse" },
  Endpoint{ "deleteFineTuningCheckpointPermission", "DELETE", "/fine_tuning/checkpoints/{fine_tuned_model_checkpoint}/permissions/{permission_id}", "", "delete_fine_tuning_checkpoint_permission", false, "fine_tuned_model_checkpoint:path,permission_id:path", "", "DeleteFineTuningCheckpointPermissionResponse" },
  Endpoint{ "deleteMessage", "DELETE", "/threads/{thread_id}/messages/{message_id}", "", "delete_message", false, "thread_id:path,message_id:path", "", "DeleteMessageResponse" },
  Endpoint{ "deleteModel", "DELETE", "/models/{model}", "", "delete_model", false, "model:path", "", "DeleteModelResponse" },
  Endpoint{ "deleteResponse", "DELETE", "/responses/{response_id}", "", "delete_response", false, "response_id:path", "", "object" },
  Endpoint{ "deleteThread", "DELETE", "/threads/{thread_id}", "", "delete_thread", false, "thread_id:path", "", "DeleteThreadResponse" },
  Endpoint{ "deleteVault", "DELETE", "/vaults/{vault_id}", "", "delete_vault", false, "vault_id:path", "", "DeletedVaultResource" },
  Endpoint{ "deleteVaultCredential", "DELETE", "/vaults/{vault_id}/credentials/{credential_id}", "", "delete_vault_credential", false, "vault_id:path,credential_id:path", "", "DeletedVaultCredentialResource" },
  Endpoint{ "deleteVectorStore", "DELETE", "/vector_stores/{vector_store_id}", "", "delete_vector_store", false, "vector_store_id:path", "", "DeleteVectorStoreResponse" },
  Endpoint{ "deleteVectorStoreFile", "DELETE", "/vector_stores/{vector_store_id}/files/{file_id}", "", "delete_vector_store_file", false, "vector_store_id:path,file_id:path", "", "DeleteVectorStoreFileResponse" },
  Endpoint{ "deleteVoice", "DELETE", "/audio/voices/{voice_id}", "", "delete_voice", false, "voice_id:path", "", "VoiceDeletedResource" },
  Endpoint{ "deleteVoiceConsent", "DELETE", "/audio/voice_consents/{consent_id}", "", "delete_voice_consent", false, "consent_id:path", "", "VoiceConsentDeletedResource" },
  Endpoint{ "download-live-recording", "GET", "/live/sessions/{session_id}/content", "", "download_live_recording", false, "session_id:path", "", "string" },
  Endpoint{ "downloadFile", "GET", "/files/{file_id}/content", "", "download_file", false, "file_id:path", "", "string" },
  Endpoint{ "fork-live-session", "POST", "/live/sessions/{session_id}/fork", "", "fork_live_session", false, "session_id:path", "LiveForkRequest", "LiveCreateResponse" },
  Endpoint{ "getAgentAutomation", "GET", "/agents/automations/{automation_id}", "", "get_agent_automation", false, "automation_id:path", "", "AutomationResource" },
  Endpoint{ "getAgentAutomationInvocation", "GET", "/agents/automations/{automation_id}/invocations/{invocation_id}", "", "get_agent_automation_invocation", false, "automation_id:path,invocation_id:path", "", "AutomationInvocationResource" },
  Endpoint{ "getAssistant", "GET", "/assistants/{assistant_id}", "", "get_assistant", true, "assistant_id:path", "", "AssistantObject" },
  Endpoint{ "getCertificate", "GET", "/organization/certificates/{certificate_id}", "", "get_certificate", false, "certificate_id:path,include:query", "", "Certificate" },
  Endpoint{ "getChatCompletion", "GET", "/chat/completions/{completion_id}", "", "get_chat_completion", false, "completion_id:path", "", "CreateChatCompletionResponse" },
  Endpoint{ "getChatCompletionMessages", "GET", "/chat/completions/{completion_id}/messages", "", "get_chat_completion_messages", false, "completion_id:path,after:query,limit:query,order:query", "", "ChatCompletionMessageList" },
  Endpoint{ "getConversation", "GET", "/conversations/{conversation_id}", "", "get_conversation", false, "conversation_id:path", "", "ConversationResource" },
  Endpoint{ "getConversationItem", "GET", "/conversations/{conversation_id}/items/{item_id}", "", "get_conversation_item", false, "conversation_id:path,item_id:path,include:query", "", "ConversationItem" },
  Endpoint{ "getEval", "GET", "/evals/{eval_id}", "", "get_eval", true, "eval_id:path", "", "Eval" },
  Endpoint{ "getEvalRun", "GET", "/evals/{eval_id}/runs/{run_id}", "", "get_eval_run", true, "eval_id:path,run_id:path", "", "EvalRun" },
  Endpoint{ "getEvalRunOutputItem", "GET", "/evals/{eval_id}/runs/{run_id}/output_items/{output_item_id}", "", "get_eval_run_output_item", true, "eval_id:path,run_id:path,output_item_id:path", "", "EvalRunOutputItem" },
  Endpoint{ "getEvalRunOutputItems", "GET", "/evals/{eval_id}/runs/{run_id}/output_items", "", "get_eval_run_output_items", true, "eval_id:path,run_id:path,after:query,limit:query,status:query,order:query", "", "EvalRunOutputItemList" },
  Endpoint{ "getEvalRuns", "GET", "/evals/{eval_id}/runs", "", "get_eval_runs", true, "eval_id:path,after:query,limit:query,order:query,status:query", "", "EvalRunList" },
  Endpoint{ "getMessage", "GET", "/threads/{thread_id}/messages/{message_id}", "", "get_message", false, "thread_id:path,message_id:path", "", "MessageObject" },
  Endpoint{ "getResponse", "GET", "/responses/{response_id}", "", "get_response", false, "response_id:path,include:query,stream:query,starting_after:query,include_obfuscation:query", "", "Response" },
  Endpoint{ "getRun", "GET", "/threads/{thread_id}/runs/{run_id}", "", "get_run", false, "thread_id:path,run_id:path", "", "RunObject" },
  Endpoint{ "getRunStep", "GET", "/threads/{thread_id}/runs/{run_id}/steps/{step_id}", "", "get_run_step", false, "thread_id:path,run_id:path,step_id:path,include[]:query", "", "RunStepObject" },
  Endpoint{ "getThread", "GET", "/threads/{thread_id}", "", "get_thread", false, "thread_id:path", "", "ThreadObject" },
  Endpoint{ "getVectorStore", "GET", "/vector_stores/{vector_store_id}", "", "get_vector_store", false, "vector_store_id:path", "", "VectorStoreObject" },
  Endpoint{ "getVectorStoreFile", "GET", "/vector_stores/{vector_store_id}/files/{file_id}", "", "get_vector_store_file", false, "vector_store_id:path,file_id:path", "", "VectorStoreFileObject" },
  Endpoint{ "getVectorStoreFileBatch", "GET", "/vector_stores/{vector_store_id}/file_batches/{batch_id}", "", "get_vector_store_file_batch", false, "vector_store_id:path,batch_id:path", "", "VectorStoreFileBatchObject" },
  Endpoint{ "getVoiceConsent", "GET", "/audio/voice_consents/{consent_id}", "", "get_voice_consent", false, "consent_id:path", "", "VoiceConsentResource" },
  Endpoint{ "hangup-live-session", "POST", "/live/sessions/{session_id}/hangup", "", "hangup_live_session", false, "session_id:path", "", "" },
  Endpoint{ "hangup-realtime-call", "POST", "/realtime/calls/{call_id}/hangup", "", "hangup_realtime_call", false, "call_id:path", "", "" },
  Endpoint{ "inviteUser", "POST", "/organization/invites", "", "invite_user", false, "", "InviteRequest", "Invite" },
  Endpoint{ "list-audit-logs", "GET", "/organization/audit_logs", "", "list_audit_logs", false, "effective_at:query,project_ids[]:query,event_types[]:query,actor_ids[]:query,actor_emails[]:query,resource_ids[]:query,tenant_only:query,limit:query,after:query,before:query", "", "ListAuditLogsResponse" },
  Endpoint{ "list-group-role-assignments", "GET", "/organization/groups/{group_id}/roles", "", "list_group_role_assignments", false, "group_id:path,limit:query,after:query,order:query", "", "RoleListResource" },
  Endpoint{ "list-group-users", "GET", "/organization/groups/{group_id}/users", "", "list_group_users", false, "group_id:path,limit:query,after:query,order:query", "", "UserListResource" },
  Endpoint{ "list-groups", "GET", "/organization/groups", "", "list_groups", false, "limit:query,after:query,order:query", "", "GroupListResource" },
  Endpoint{ "list-invites", "GET", "/organization/invites", "", "list_invites", false, "limit:query,after:query", "", "InviteListResponse" },
  Endpoint{ "list-organization-spend-alerts", "GET", "/organization/spend_alerts", "", "list_organization_spend_alerts", false, "limit:query,order:query,after:query,before:query", "", "OrganizationSpendAlertListResource" },
  Endpoint{ "list-project-api-keys", "GET", "/organization/projects/{project_id}/api_keys", "", "list_project_api_keys", false, "project_id:path,limit:query,after:query,owner_project_access:query", "", "ProjectApiKeyListResponse" },
  Endpoint{ "list-project-group-role-assignments", "GET", "/projects/{project_id}/groups/{group_id}/roles", "", "list_project_group_role_assignments", false, "project_id:path,group_id:path,limit:query,after:query,order:query", "", "RoleListResource" },
  Endpoint{ "list-project-groups", "GET", "/organization/projects/{project_id}/groups", "", "list_project_groups", false, "project_id:path,limit:query,after:query,order:query", "", "ProjectGroupListResource" },
  Endpoint{ "list-project-rate-limits", "GET", "/organization/projects/{project_id}/rate_limits", "", "list_project_rate_limits", false, "project_id:path,limit:query,after:query,before:query", "", "ProjectRateLimitListResponse" },
  Endpoint{ "list-project-roles", "GET", "/projects/{project_id}/roles", "", "list_project_roles", false, "project_id:path,limit:query,after:query,order:query", "", "PublicRoleListResource" },
  Endpoint{ "list-project-service-accounts", "GET", "/organization/projects/{project_id}/service_accounts", "", "list_project_service_accounts", false, "project_id:path,limit:query,after:query", "", "ProjectServiceAccountListResponse" },
  Endpoint{ "list-project-spend-alerts", "GET", "/organization/projects/{project_id}/spend_alerts", "", "list_project_spend_alerts", false, "project_id:path,limit:query,order:query,after:query,before:query", "", "ProjectSpendAlertListResource" },
  Endpoint{ "list-project-user-role-assignments", "GET", "/projects/{project_id}/users/{user_id}/roles", "", "list_project_user_role_assignments", false, "project_id:path,user_id:path,limit:query,after:query,order:query", "", "RoleListResource" },
  Endpoint{ "list-project-users", "GET", "/organization/projects/{project_id}/users", "", "list_project_users", false, "project_id:path,limit:query,after:query", "", "ProjectUserListResponse" },
  Endpoint{ "list-projects", "GET", "/organization/projects", "", "list_projects", false, "limit:query,after:query,include_archived:query", "", "ProjectListResponse" },
  Endpoint{ "list-roles", "GET", "/organization/roles", "", "list_roles", false, "limit:query,after:query,order:query", "", "PublicRoleListResource" },
  Endpoint{ "list-user-role-assignments", "GET", "/organization/users/{user_id}/roles", "", "list_user_role_assignments", false, "user_id:path,limit:query,after:query,order:query", "", "RoleListResource" },
  Endpoint{ "list-users", "GET", "/organization/users", "", "list_users", false, "limit:query,after:query,emails:query", "", "UserListResponse" },
  Endpoint{ "listAgentAutomationInvocations", "GET", "/agents/automations/{automation_id}/invocations", "", "list_agent_automation_invocations", false, "automation_id:path,limit:query,order:query,after:query", "", "object" },
  Endpoint{ "listAgentAutomations", "GET", "/agents/automations", "", "list_agent_automations", false, "limit:query,order:query,after:query,session_id:query", "", "object" },
  Endpoint{ "listAgentEnvironmentFiles", "GET", "/agents/environments/{environment_id}/files", "", "list_agent_environment_files", false, "environment_id:path,path:query,limit:query,order:query,page:query", "", "EnvironmentFileListResource" },
  Endpoint{ "listAgentEnvironmentTemplates", "GET", "/agents/environments/templates", "", "list_agent_environment_templates", false, "limit:query,order:query,after:query", "", "EnvironmentTemplateListResource" },
  Endpoint{ "listAgentEnvironments", "GET", "/agents/environments", "", "list_agent_environments", false, "limit:query,order:query,after:query,type:query", "", "AgentEnvironmentListResource" },
  Endpoint{ "listAgentSessionArtifacts", "GET", "/agents/sessions/{session_id}/artifacts", "", "list_agent_session_artifacts", false, "session_id:path,limit:query,order:query,after:query,environment_id:query", "", "SessionArtifactListResource" },
  Endpoint{ "listAgentSessionEvents", "GET", "/agents/sessions/{session_id}/events", "", "list_agent_session_events", false, "session_id:path,include_obfuscation:query", "", "SessionEvent" },
  Endpoint{ "listAgentSessionItems", "GET", "/agents/sessions/{session_id}/items", "", "list_agent_session_items", false, "session_id:path,limit:query,order:query,after:query", "", "SessionItemListResource" },
  Endpoint{ "listAgentSessionSubagentItems", "GET", "/agents/sessions/{session_id}/subagents/{subagent_id}/items", "", "list_agent_session_subagent_items", false, "session_id:path,subagent_id:path,limit:query,order:query,after:query", "", "SessionItemListResource" },
  Endpoint{ "listAgentSessionSubagentTurnItems", "GET", "/agents/sessions/{session_id}/subagents/{subagent_id}/turns/{turn_id}/items", "", "list_agent_session_subagent_turn_items", false, "session_id:path,subagent_id:path,turn_id:path,limit:query,order:query,after:query", "", "SessionItemListResource" },
  Endpoint{ "listAgentSessionSubagentTurns", "GET", "/agents/sessions/{session_id}/subagents/{subagent_id}/turns", "", "list_agent_session_subagent_turns", false, "session_id:path,subagent_id:path,limit:query,order:query,after:query", "", "SessionTurnListResource" },
  Endpoint{ "listAgentSessionSubagents", "GET", "/agents/sessions/{session_id}/subagents", "", "list_agent_session_subagents", false, "session_id:path,limit:query,order:query,after:query", "", "object" },
  Endpoint{ "listAgentSessionTraces", "GET", "/agents/sessions/{session_id}/traces", "", "list_agent_session_traces", false, "session_id:path,limit:query,order:query,after:query", "", "SessionTraceListResource" },
  Endpoint{ "listAgentSessionTurnItems", "GET", "/agents/sessions/{session_id}/turns/{turn_id}/items", "", "list_agent_session_turn_items", false, "session_id:path,turn_id:path,limit:query,order:query,after:query", "", "SessionItemListResource" },
  Endpoint{ "listAgentSessionTurns", "GET", "/agents/sessions/{session_id}/turns", "", "list_agent_session_turns", false, "session_id:path,limit:query,order:query,after:query", "", "SessionTurnListResource" },
  Endpoint{ "listAgentSessions", "GET", "/agents/sessions", "", "list_agent_sessions", false, "limit:query,order:query,after:query,agent_id:query,metadata:query", "", "SessionListResource" },
  Endpoint{ "listAgents", "GET", "/agents", "", "list_agents", false, "limit:query,order:query,after:query", "", "AgentListResource" },
  Endpoint{ "listAssistants", "GET", "/assistants", "", "list_assistants", true, "limit:query,order:query,after:query,before:query", "", "ListAssistantsResponse" },
  Endpoint{ "listBatches", "GET", "/batches", "", "list_batches", false, "after:query,limit:query", "", "ListBatchesResponse" },
  Endpoint{ "listChatCompletions", "GET", "/chat/completions", "", "list_chat_completions", false, "model:query,metadata:query,after:query,limit:query,order:query", "", "ChatCompletionList" },
  Endpoint{ "listConversationItems", "GET", "/conversations/{conversation_id}/items", "", "list_conversation_items", false, "conversation_id:path,limit:query,order:query,after:query,include:query", "", "ConversationItemList" },
  Endpoint{ "listEvals", "GET", "/evals", "", "list_evals", true, "after:query,limit:query,order:query,order_by:query", "", "EvalList" },
  Endpoint{ "listFiles", "GET", "/files", "", "list_files", false, "purpose:query,limit:query,order:query,after:query", "", "ListFilesResponse" },
  Endpoint{ "listFilesInVectorStoreBatch", "GET", "/vector_stores/{vector_store_id}/file_batches/{batch_id}/files", "", "list_files_in_vector_store_batch", false, "vector_store_id:path,batch_id:path,limit:query,order:query,after:query,before:query,filter:query", "", "ListVectorStoreFilesResponse" },
  Endpoint{ "listFineTuningCheckpointPermissions", "GET", "/fine_tuning/checkpoints/{fine_tuned_model_checkpoint}/permissions", "", "list_fine_tuning_checkpoint_permissions", false, "fine_tuned_model_checkpoint:path,project_id:query,after:query,limit:query,order:query", "", "ListFineTuningCheckpointPermissionResponse" },
  Endpoint{ "listFineTuningEvents", "GET", "/fine_tuning/jobs/{fine_tuning_job_id}/events", "", "list_fine_tuning_events", false, "fine_tuning_job_id:path,after:query,limit:query", "", "ListFineTuningJobEventsResponse" },
  Endpoint{ "listFineTuningJobCheckpoints", "GET", "/fine_tuning/jobs/{fine_tuning_job_id}/checkpoints", "", "list_fine_tuning_job_checkpoints", false, "fine_tuning_job_id:path,after:query,limit:query", "", "ListFineTuningJobCheckpointsResponse" },
  Endpoint{ "listInputItems", "GET", "/responses/{response_id}/input_items", "", "list_input_items", false, "response_id:path,limit:query,order:query,after:query,include:query", "", "ResponseItemList" },
  Endpoint{ "listMessages", "GET", "/threads/{thread_id}/messages", "", "list_messages", false, "thread_id:path,limit:query,order:query,after:query,before:query,run_id:query", "", "ListMessagesResponse" },
  Endpoint{ "listModels", "GET", "/models", "", "list_models", false, "", "", "ListModelsResponse" },
  Endpoint{ "listOrganizationCertificates", "GET", "/organization/certificates", "", "list_organization_certificates", false, "limit:query,after:query,order:query", "", "ListCertificatesResponse" },
  Endpoint{ "listPaginatedFineTuningJobs", "GET", "/fine_tuning/jobs", "", "list_paginated_fine_tuning_jobs", false, "after:query,limit:query,metadata:query", "", "ListPaginatedFineTuningJobsResponse" },
  Endpoint{ "listProjectCertificates", "GET", "/organization/projects/{project_id}/certificates", "", "list_project_certificates", false, "project_id:path,limit:query,after:query,order:query", "", "ListProjectCertificatesResponse" },
  Endpoint{ "listRunSteps", "GET", "/threads/{thread_id}/runs/{run_id}/steps", "", "list_run_steps", false, "thread_id:path,run_id:path,limit:query,order:query,after:query,before:query,include[]:query", "", "ListRunStepsResponse" },
  Endpoint{ "listRuns", "GET", "/threads/{thread_id}/runs", "", "list_runs", false, "thread_id:path,limit:query,order:query,after:query,before:query", "", "ListRunsResponse" },
  Endpoint{ "listVaultCredentials", "GET", "/vaults/{vault_id}/credentials", "", "list_vault_credentials", false, "vault_id:path,limit:query,order:query,after:query,metadata:query,status:query", "", "VaultCredentialListResource" },
  Endpoint{ "listVaults", "GET", "/vaults", "", "list_vaults", false, "limit:query,order:query,after:query,metadata:query,status:query", "", "VaultListResource" },
  Endpoint{ "listVectorStoreFiles", "GET", "/vector_stores/{vector_store_id}/files", "", "list_vector_store_files", false, "vector_store_id:path,limit:query,order:query,after:query,before:query,filter:query", "", "ListVectorStoreFilesResponse" },
  Endpoint{ "listVectorStores", "GET", "/vector_stores", "", "list_vector_stores", false, "limit:query,order:query,after:query,before:query", "", "ListVectorStoresResponse" },
  Endpoint{ "listVoiceConsents", "GET", "/audio/voice_consents", "", "list_voice_consents", false, "after:query,limit:query", "", "VoiceConsentListResource" },
  Endpoint{ "modify-project", "POST", "/organization/projects/{project_id}", "", "modify_project", false, "project_id:path", "ProjectUpdateRequest", "Project" },
  Endpoint{ "modify-project-user", "POST", "/organization/projects/{project_id}/users/{user_id}", "", "modify_project_user", false, "project_id:path,user_id:path", "ProjectUserUpdateRequest", "ProjectUser" },
  Endpoint{ "modify-user", "POST", "/organization/users/{user_id}", "", "modify_user", false, "user_id:path", "UserRoleUpdateRequest", "User" },
  Endpoint{ "modifyAssistant", "POST", "/assistants/{assistant_id}", "", "modify_assistant", true, "assistant_id:path", "ModifyAssistantRequest", "AssistantObject" },
  Endpoint{ "modifyCertificate", "POST", "/organization/certificates/{certificate_id}", "", "modify_certificate", false, "certificate_id:path", "ModifyCertificateRequest", "Certificate" },
  Endpoint{ "modifyMessage", "POST", "/threads/{thread_id}/messages/{message_id}", "", "modify_message", false, "thread_id:path,message_id:path", "ModifyMessageRequest", "MessageObject" },
  Endpoint{ "modifyRun", "POST", "/threads/{thread_id}/runs/{run_id}", "", "modify_run", false, "thread_id:path,run_id:path", "ModifyRunRequest", "RunObject" },
  Endpoint{ "modifyThread", "POST", "/threads/{thread_id}", "", "modify_thread", false, "thread_id:path", "ModifyThreadRequest", "ThreadObject" },
  Endpoint{ "modifyVectorStore", "POST", "/vector_stores/{vector_store_id}", "", "modify_vector_store", false, "vector_store_id:path", "UpdateVectorStoreRequest", "VectorStoreObject" },
  Endpoint{ "pauseAgentAutomation", "POST", "/agents/automations/{automation_id}/pause", "", "pause_agent_automation", false, "automation_id:path", "", "AutomationResource" },
  Endpoint{ "pauseFineTuningJob", "POST", "/fine_tuning/jobs/{fine_tuning_job_id}/pause", "", "pause_fine_tuning_job", false, "fine_tuning_job_id:path", "", "FineTuningJob" },
  Endpoint{ "refer-live-session", "POST", "/live/sessions/{session_id}/refer", "", "refer_live_session", false, "session_id:path", "LiveCallReferRequest", "" },
  Endpoint{ "refer-realtime-call", "POST", "/realtime/calls/{call_id}/refer", "", "refer_realtime_call", false, "call_id:path", "RealtimeCallReferRequest", "" },
  Endpoint{ "reject-live-session", "POST", "/live/sessions/{session_id}/reject", "", "reject_live_session", false, "session_id:path", "LiveCallRejectRequest", "" },
  Endpoint{ "reject-realtime-call", "POST", "/realtime/calls/{call_id}/reject", "", "reject_realtime_call", false, "call_id:path", "RealtimeCallRejectRequest", "" },
  Endpoint{ "remove-group-user", "DELETE", "/organization/groups/{group_id}/users/{user_id}", "", "remove_group_user", false, "group_id:path,user_id:path", "", "GroupUserDeletedResource" },
  Endpoint{ "remove-project-group", "DELETE", "/organization/projects/{project_id}/groups/{group_id}", "", "remove_project_group", false, "project_id:path,group_id:path", "", "ProjectGroupDeletedResource" },
  Endpoint{ "resumeAgentAutomation", "POST", "/agents/automations/{automation_id}/resume", "", "resume_agent_automation", false, "automation_id:path", "", "AutomationResource" },
  Endpoint{ "resumeFineTuningJob", "POST", "/fine_tuning/jobs/{fine_tuning_job_id}/resume", "", "resume_fine_tuning_job", false, "fine_tuning_job_id:path", "", "FineTuningJob" },
  Endpoint{ "retrieve-group", "GET", "/organization/groups/{group_id}", "", "retrieve_group", false, "group_id:path", "", "GroupResponse" },
  Endpoint{ "retrieve-group-role", "GET", "/organization/groups/{group_id}/roles/{role_id}", "", "retrieve_group_role", false, "group_id:path,role_id:path", "", "AssignedRoleDetails" },
  Endpoint{ "retrieve-group-user", "GET", "/organization/groups/{group_id}/users/{user_id}", "", "retrieve_group_user", false, "group_id:path,user_id:path", "", "GroupMemberUser" },
  Endpoint{ "retrieve-invite", "GET", "/organization/invites/{invite_id}", "", "retrieve_invite", false, "invite_id:path", "", "Invite" },
  Endpoint{ "retrieve-organization-data-retention", "GET", "/organization/data_retention", "", "retrieve_organization_data_retention", false, "", "", "OrganizationDataRetention" },
  Endpoint{ "retrieve-organization-spend-alert", "GET", "/organization/spend_alerts/{alert_id}", "", "retrieve_organization_spend_alert", false, "alert_id:path", "", "OrganizationSpendAlert" },
  Endpoint{ "retrieve-project", "GET", "/organization/projects/{project_id}", "", "retrieve_project", false, "project_id:path", "", "Project" },
  Endpoint{ "retrieve-project-api-key", "GET", "/organization/projects/{project_id}/api_keys/{api_key_id}", "", "retrieve_project_api_key", false, "project_id:path,api_key_id:path", "", "ProjectApiKey" },
  Endpoint{ "retrieve-project-data-retention", "GET", "/organization/projects/{project_id}/data_retention", "", "retrieve_project_data_retention", false, "project_id:path", "", "ProjectDataRetention" },
  Endpoint{ "retrieve-project-group", "GET", "/organization/projects/{project_id}/groups/{group_id}", "", "retrieve_project_group", false, "project_id:path,group_id:path,group_type:query", "", "ProjectGroup" },
  Endpoint{ "retrieve-project-group-role", "GET", "/projects/{project_id}/groups/{group_id}/roles/{role_id}", "", "retrieve_project_group_role", false, "project_id:path,group_id:path,role_id:path", "", "AssignedRoleDetails" },
  Endpoint{ "retrieve-project-hosted-tool-permissions", "GET", "/organization/projects/{project_id}/hosted_tool_permissions", "", "retrieve_project_hosted_tool_permissions", false, "project_id:path", "", "ProjectHostedToolPermissions" },
  Endpoint{ "retrieve-project-model-permissions", "GET", "/organization/projects/{project_id}/model_permissions", "", "retrieve_project_model_permissions", false, "project_id:path", "", "ProjectModelPermissions" },
  Endpoint{ "retrieve-project-role", "GET", "/projects/{project_id}/roles/{role_id}", "", "retrieve_project_role", false, "project_id:path,role_id:path", "", "Role" },
  Endpoint{ "retrieve-project-service-account", "GET", "/organization/projects/{project_id}/service_accounts/{service_account_id}", "", "retrieve_project_service_account", false, "project_id:path,service_account_id:path", "", "ProjectServiceAccount" },
  Endpoint{ "retrieve-project-spend-alert", "GET", "/organization/projects/{project_id}/spend_alerts/{alert_id}", "", "retrieve_project_spend_alert", false, "project_id:path,alert_id:path", "", "ProjectSpendAlert" },
  Endpoint{ "retrieve-project-user", "GET", "/organization/projects/{project_id}/users/{user_id}", "", "retrieve_project_user", false, "project_id:path,user_id:path", "", "ProjectUser" },
  Endpoint{ "retrieve-project-user-role", "GET", "/projects/{project_id}/users/{user_id}/roles/{role_id}", "", "retrieve_project_user_role", false, "project_id:path,user_id:path,role_id:path", "", "AssignedRoleDetails" },
  Endpoint{ "retrieve-role", "GET", "/organization/roles/{role_id}", "", "retrieve_role", false, "role_id:path", "", "Role" },
  Endpoint{ "retrieve-user", "GET", "/organization/users/{user_id}", "", "retrieve_user", false, "user_id:path", "", "User" },
  Endpoint{ "retrieve-user-role", "GET", "/organization/users/{user_id}/roles/{role_id}", "", "retrieve_user_role", false, "user_id:path,role_id:path", "", "AssignedRoleDetails" },
  Endpoint{ "retrieveAgent", "GET", "/agents/{agent_id}", "", "retrieve_agent", false, "agent_id:path", "", "AgentResource" },
  Endpoint{ "retrieveAgentEnvironment", "GET", "/agents/environments/{environment_id}", "", "retrieve_agent_environment", false, "environment_id:path", "", "PublicEnvironmentResource" },
  Endpoint{ "retrieveAgentEnvironmentTemplate", "GET", "/agents/environments/templates/{environment_template_id}", "", "retrieve_agent_environment_template", false, "environment_template_id:path", "", "EnvironmentTemplateResource" },
  Endpoint{ "retrieveAgentSession", "GET", "/agents/sessions/{session_id}", "", "retrieve_agent_session", false, "session_id:path", "", "SessionResource" },
  Endpoint{ "retrieveAgentSessionArtifact", "GET", "/agents/sessions/{session_id}/artifacts/{artifact_id}", "", "retrieve_agent_session_artifact", false, "session_id:path,artifact_id:path", "", "SessionArtifactResource" },
  Endpoint{ "retrieveAgentSessionArtifactContent", "GET", "/agents/sessions/{session_id}/artifacts/{artifact_id}/content", "", "retrieve_agent_session_artifact_content", false, "session_id:path,artifact_id:path", "", "string" },
  Endpoint{ "retrieveAgentSessionSubagent", "GET", "/agents/sessions/{session_id}/subagents/{subagent_id}", "", "retrieve_agent_session_subagent", false, "session_id:path,subagent_id:path", "", "SubagentResource" },
  Endpoint{ "retrieveAgentSessionSubagentTurn", "GET", "/agents/sessions/{session_id}/subagents/{subagent_id}/turns/{turn_id}", "", "retrieve_agent_session_subagent_turn", false, "session_id:path,subagent_id:path,turn_id:path", "", "TurnResource" },
  Endpoint{ "retrieveAgentSessionTurn", "GET", "/agents/sessions/{session_id}/turns/{turn_id}", "", "retrieve_agent_session_turn", false, "session_id:path,turn_id:path", "", "TurnResource" },
  Endpoint{ "retrieveBatch", "GET", "/batches/{batch_id}", "", "retrieve_batch", false, "batch_id:path", "", "Batch" },
  Endpoint{ "retrieveFile", "GET", "/files/{file_id}", "", "retrieve_file", false, "file_id:path", "", "OpenAIFile" },
  Endpoint{ "retrieveFineTuningJob", "GET", "/fine_tuning/jobs/{fine_tuning_job_id}", "", "retrieve_fine_tuning_job", false, "fine_tuning_job_id:path", "", "FineTuningJob" },
  Endpoint{ "retrieveModel", "GET", "/models/{model}", "", "retrieve_model", false, "model:path", "", "Model" },
  Endpoint{ "retrieveVault", "GET", "/vaults/{vault_id}", "", "retrieve_vault", false, "vault_id:path", "", "VaultResource" },
  Endpoint{ "retrieveVaultCredential", "GET", "/vaults/{vault_id}/credentials/{credential_id}", "", "retrieve_vault_credential", false, "vault_id:path,credential_id:path", "", "VaultCredentialResource" },
  Endpoint{ "retrieveVectorStoreFileContent", "GET", "/vector_stores/{vector_store_id}/files/{file_id}/content", "", "retrieve_vector_store_file_content", false, "vector_store_id:path,file_id:path", "", "VectorStoreFileContentResponse" },
  Endpoint{ "rotateVaultCredential", "POST", "/vaults/{vault_id}/credentials/{credential_id}", "", "rotate_vault_credential", false, "vault_id:path,credential_id:path", "RotateVaultCredentialParams", "VaultCredentialResource" },
  Endpoint{ "runGrader", "POST", "/fine_tuning/alpha/graders/run", "", "run_grader", false, "", "RunGraderRequest", "RunGraderResponse" },
  Endpoint{ "searchVectorStore", "POST", "/vector_stores/{vector_store_id}/search", "", "search_vector_store", false, "vector_store_id:path", "VectorStoreSearchRequest", "VectorStoreSearchResultsPage" },
  Endpoint{ "submitToolOuputsToRun", "POST", "/threads/{thread_id}/runs/{run_id}/submit_tool_outputs", "", "submit_tool_ouputs_to_run", false, "thread_id:path,run_id:path", "SubmitToolOutputsRunRequest", "RunObject" },
  Endpoint{ "unassign-group-role", "DELETE", "/organization/groups/{group_id}/roles/{role_id}", "", "unassign_group_role", false, "group_id:path,role_id:path", "", "DeletedRoleAssignmentResource" },
  Endpoint{ "unassign-project-group-role", "DELETE", "/projects/{project_id}/groups/{group_id}/roles/{role_id}", "", "unassign_project_group_role", false, "project_id:path,group_id:path,role_id:path", "", "DeletedRoleAssignmentResource" },
  Endpoint{ "unassign-project-user-role", "DELETE", "/projects/{project_id}/users/{user_id}/roles/{role_id}", "", "unassign_project_user_role", false, "project_id:path,user_id:path,role_id:path", "", "DeletedRoleAssignmentResource" },
  Endpoint{ "unassign-user-role", "DELETE", "/organization/users/{user_id}/roles/{role_id}", "", "unassign_user_role", false, "user_id:path,role_id:path", "", "DeletedRoleAssignmentResource" },
  Endpoint{ "update-group", "POST", "/organization/groups/{group_id}", "", "update_group", false, "group_id:path", "UpdateGroupBody", "GroupResourceWithSuccess" },
  Endpoint{ "update-organization-data-retention", "POST", "/organization/data_retention", "", "update_organization_data_retention", false, "", "UpdateOrganizationDataRetentionBody", "OrganizationDataRetention" },
  Endpoint{ "update-organization-spend-alert", "POST", "/organization/spend_alerts/{alert_id}", "", "update_organization_spend_alert", false, "alert_id:path", "CreateSpendAlertBody", "OrganizationSpendAlert" },
  Endpoint{ "update-project-api-key", "POST", "/organization/projects/{project_id}/api_keys/{api_key_id}", "", "update_project_api_key", false, "project_id:path,api_key_id:path", "UpdateProjectApiKeyBody", "ProjectApiKey" },
  Endpoint{ "update-project-data-retention", "POST", "/organization/projects/{project_id}/data_retention", "", "update_project_data_retention", false, "project_id:path", "UpdateProjectDataRetentionBody", "ProjectDataRetention" },
  Endpoint{ "update-project-hosted-tool-permissions", "POST", "/organization/projects/{project_id}/hosted_tool_permissions", "", "update_project_hosted_tool_permissions", false, "project_id:path", "ProjectHostedToolPermissionsUpdateRequest", "ProjectHostedToolPermissions" },
  Endpoint{ "update-project-model-permissions", "POST", "/organization/projects/{project_id}/model_permissions", "", "update_project_model_permissions", false, "project_id:path", "ProjectModelPermissionsUpdateRequest", "ProjectModelPermissions" },
  Endpoint{ "update-project-rate-limits", "POST", "/organization/projects/{project_id}/rate_limits/{rate_limit_id}", "", "update_project_rate_limits", false, "project_id:path,rate_limit_id:path", "ProjectRateLimitUpdateRequest", "ProjectRateLimit" },
  Endpoint{ "update-project-role", "POST", "/projects/{project_id}/roles/{role_id}", "", "update_project_role", false, "project_id:path,role_id:path", "PublicUpdateOrganizationRoleBody", "Role" },
  Endpoint{ "update-project-service-account", "POST", "/organization/projects/{project_id}/service_accounts/{service_account_id}", "", "update_project_service_account", false, "project_id:path,service_account_id:path", "UpdateProjectServiceAccountBody", "ProjectServiceAccount" },
  Endpoint{ "update-project-spend-alert", "POST", "/organization/projects/{project_id}/spend_alerts/{alert_id}", "", "update_project_spend_alert", false, "project_id:path,alert_id:path", "CreateSpendAlertBody", "ProjectSpendAlert" },
  Endpoint{ "update-role", "POST", "/organization/roles/{role_id}", "", "update_role", false, "role_id:path", "PublicUpdateOrganizationRoleBody", "Role" },
  Endpoint{ "updateAgent", "POST", "/agents/{agent_id}", "", "update_agent", false, "agent_id:path", "UpdateAgentParams", "AgentResource" },
  Endpoint{ "updateAgentAutomation", "POST", "/agents/automations/{automation_id}", "", "update_agent_automation", false, "automation_id:path", "UpdateAutomationParams", "AutomationResource" },
  Endpoint{ "updateAgentEnvironmentTemplate", "POST", "/agents/environments/templates/{environment_template_id}", "", "update_agent_environment_template", false, "environment_template_id:path", "UpdateEnvironmentTemplateParams", "EnvironmentTemplateResource" },
  Endpoint{ "updateAgentSession", "POST", "/agents/sessions/{session_id}", "", "update_agent_session", false, "session_id:path", "UpdateAgentSessionParams", "SessionResource" },
  Endpoint{ "updateChatCompletion", "POST", "/chat/completions/{completion_id}", "", "update_chat_completion", false, "completion_id:path", "object", "CreateChatCompletionResponse" },
  Endpoint{ "updateConversation", "POST", "/conversations/{conversation_id}", "", "update_conversation", false, "conversation_id:path", "UpdateConversationBody", "ConversationResource" },
  Endpoint{ "updateEval", "POST", "/evals/{eval_id}", "", "update_eval", true, "eval_id:path", "object", "Eval" },
  Endpoint{ "updateVault", "POST", "/vaults/{vault_id}", "", "update_vault", false, "vault_id:path", "UpdateVaultParams", "VaultResource" },
  Endpoint{ "updateVectorStoreFileAttributes", "POST", "/vector_stores/{vector_store_id}/files/{file_id}", "", "update_vector_store_file_attributes", false, "vector_store_id:path,file_id:path", "UpdateVectorStoreFileAttributesRequest", "VectorStoreFileObject" },
  Endpoint{ "updateVoiceConsent", "POST", "/audio/voice_consents/{consent_id}", "", "update_voice_consent", false, "consent_id:path", "UpdateVoiceConsentRequest", "VoiceConsentResource" },
  Endpoint{ "uploadCertificate", "POST", "/organization/certificates", "", "upload_certificate", false, "", "UploadCertificateRequest", "Certificate" },
  Endpoint{ "usage-audio-speeches", "GET", "/organization/usage/audio_speeches", "", "usage_audio_speeches", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,user_ids:query,api_key_ids:query,models:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-audio-transcriptions", "GET", "/organization/usage/audio_transcriptions", "", "usage_audio_transcriptions", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,user_ids:query,api_key_ids:query,models:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-code-interpreter-sessions", "GET", "/organization/usage/code_interpreter_sessions", "", "usage_code_interpreter_sessions", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-completions", "GET", "/organization/usage/completions", "", "usage_completions", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,user_ids:query,api_key_ids:query,models:query,batch:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-costs", "GET", "/organization/costs", "", "usage_costs", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,api_key_ids:query,line_items:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-embeddings", "GET", "/organization/usage/embeddings", "", "usage_embeddings", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,user_ids:query,api_key_ids:query,models:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-file-search-calls", "GET", "/organization/usage/file_search_calls", "", "usage_file_search_calls", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,user_ids:query,api_key_ids:query,vector_store_ids:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-images", "GET", "/organization/usage/images", "", "usage_images", false, "start_time:query,end_time:query,bucket_width:query,sources:query,sizes:query,project_ids:query,user_ids:query,api_key_ids:query,models:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-moderations", "GET", "/organization/usage/moderations", "", "usage_moderations", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,user_ids:query,api_key_ids:query,models:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-vector-stores", "GET", "/organization/usage/vector_stores", "", "usage_vector_stores", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "usage-web-search-calls", "GET", "/organization/usage/web_search_calls", "", "usage_web_search_calls", false, "start_time:query,end_time:query,bucket_width:query,project_ids:query,user_ids:query,api_key_ids:query,models:query,context_levels:query,group_by:query,limit:query,page:query", "", "UsageResponse" },
  Endpoint{ "validateGrader", "POST", "/fine_tuning/alpha/graders/validate", "", "validate_grader", false, "", "ValidateGraderRequest", "ValidateGraderResponse" },
}};

inline constexpr std::string_view addanexternalkeyconfigforanorganization_path = "/organization/external_keys";
inline constexpr std::string_view cancel_chat_session_method_path = "/chatkit/sessions/{session_id}/cancel";
inline constexpr std::string_view compactconversation_path = "/responses/compact";
inline constexpr std::string_view create_chat_session_method_path = "/chatkit/sessions";
inline constexpr std::string_view create_container_path = "/containers";
inline constexpr std::string_view create_container_file_path = "/containers/{container_id}/files";
inline constexpr std::string_view create_platformworkloadidentityfederationrule_path = "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules";
inline constexpr std::string_view create_platformworkloadidentityprovider_path = "/organization/workload_identity_providers";
inline constexpr std::string_view create_skill_path = "/skills";
inline constexpr std::string_view create_skill_version_path = "/skills/{skill_id}/versions";
inline constexpr std::string_view create_video_character_path = "/videos/characters";
inline constexpr std::string_view create_video_edit_path = "/videos/edits";
inline constexpr std::string_view create_video_extend_path = "/videos/extensions";
inline constexpr std::string_view create_video_remix_path = "/videos/{video_id}/remix";
inline constexpr std::string_view create_webhook_endpoint_path = "/webhook_endpoints";
inline constexpr std::string_view createan_ap_ikeyforaserviceaccount_path = "/organization/projects/{project_id}/service_accounts/{service_account_id}/api_keys";
inline constexpr std::string_view createanexternalstorageconfiguration_path = "/organization/external_storage";
inline constexpr std::string_view createcontentprovenancecheck_path = "/content_provenance_checks";
inline constexpr std::string_view delete_container_path = "/containers/{container_id}";
inline constexpr std::string_view delete_container_file_path = "/containers/{container_id}/files/{file_id}";
inline constexpr std::string_view delete_platformworkloadidentityfederationrule_path = "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules/{workload_identity_federation_rule_id}";
inline constexpr std::string_view delete_platformworkloadidentityprovider_path = "/organization/workload_identity_providers/{workload_identity_provider_id}";
inline constexpr std::string_view delete_skill_path = "/skills/{skill_id}";
inline constexpr std::string_view delete_skill_version_path = "/skills/{skill_id}/versions/{version}";
inline constexpr std::string_view delete_thread_method_path = "/chatkit/threads/{thread_id}";
inline constexpr std::string_view delete_video_path = "/videos/{video_id}";
inline constexpr std::string_view delete_webhook_endpoint_path = "/webhook_endpoints/{webhook_endpoint_id}";
inline constexpr std::string_view deleteanexternalkeyconfigfortheuser_sorganization_path = "/organization/external_keys/{external_key_id}";
inline constexpr std::string_view deleteanexternalstorageconfiguration_path = "/organization/external_storage/{external_storage_id}";
inline constexpr std::string_view deleteorganizationspendlimit_path = "/organization/spend_limit";
inline constexpr std::string_view deleteprojectspendlimit_path = "/organization/projects/{project_id}/spend_limit";
inline constexpr std::string_view get_skill_path = "/skills/{skill_id}";
inline constexpr std::string_view get_skill_content_path = "/skills/{skill_id}/content";
inline constexpr std::string_view get_skill_version_path = "/skills/{skill_id}/versions/{version}";
inline constexpr std::string_view get_skill_version_content_path = "/skills/{skill_id}/versions/{version}/content";
inline constexpr std::string_view get_thread_method_path = "/chatkit/threads/{thread_id}";
inline constexpr std::string_view get_video_path = "/videos/{video_id}";
inline constexpr std::string_view get_video_character_path = "/videos/characters/{character_id}";
inline constexpr std::string_view getanexternalstorageconfiguration_path = "/organization/external_storage/{external_storage_id}";
inline constexpr std::string_view getinputtokencounts_path = "/responses/input_tokens";
inline constexpr std::string_view getorganizationspendlimit_path = "/organization/spend_limit";
inline constexpr std::string_view getprojectsafetyalert_path = "/safety/alerts/{id}";
inline constexpr std::string_view getprojectspendlimit_path = "/organization/projects/{project_id}/spend_limit";
inline constexpr std::string_view getsafetycase_path = "/safety/cases/{id}";
inline constexpr std::string_view list_container_files_path = "/containers/{container_id}/files";
inline constexpr std::string_view list_containers_path = "/containers";
inline constexpr std::string_view list_platformworkloadidentityfederationrules_path = "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules";
inline constexpr std::string_view list_platformworkloadidentityproviders_path = "/organization/workload_identity_providers";
inline constexpr std::string_view list_skill_versions_path = "/skills/{skill_id}/versions";
inline constexpr std::string_view list_skills_path = "/skills";
inline constexpr std::string_view list_thread_items_method_path = "/chatkit/threads/{thread_id}/items";
inline constexpr std::string_view list_threads_method_path = "/chatkit/threads";
inline constexpr std::string_view list_videos_path = "/videos";
inline constexpr std::string_view list_webhook_endpoints_path = "/webhook_endpoints";
inline constexpr std::string_view list_webhook_event_types_path = "/webhook_event_types";
inline constexpr std::string_view listexternalstorageconfigurations_path = "/organization/external_storage";
inline constexpr std::string_view listtheexternalkeyconfigsregisteredontheuser_sorganization_path = "/organization/external_keys";
inline constexpr std::string_view organization_decisionsusage_path = "/organization/usage/decisions";
inline constexpr std::string_view retrieve_container_path = "/containers/{container_id}";
inline constexpr std::string_view retrieve_container_file_path = "/containers/{container_id}/files/{file_id}";
inline constexpr std::string_view retrieve_container_file_content_path = "/containers/{container_id}/files/{file_id}/content";
inline constexpr std::string_view retrieve_platformworkloadidentityfederationrule_path = "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules/{workload_identity_federation_rule_id}";
inline constexpr std::string_view retrieve_platformworkloadidentityprovider_path = "/organization/workload_identity_providers/{workload_identity_provider_id}";
inline constexpr std::string_view retrieve_video_content_path = "/videos/{video_id}/content";
inline constexpr std::string_view retrieve_webhook_endpoint_path = "/webhook_endpoints/{webhook_endpoint_id}";
inline constexpr std::string_view retrieveanexternalkeyregistration_path = "/organization/external_keys/{external_key_id}";
inline constexpr std::string_view retrieveprojectservicetiersettings_path = "/organization/projects/{project_id}/service_tier_settings";
inline constexpr std::string_view rotate_webhook_endpoint_signing_secret_path = "/webhook_endpoints/{webhook_endpoint_id}/rotate_secret";
inline constexpr std::string_view test_webhook_endpoint_path = "/webhook_endpoints/{webhook_endpoint_id}/test";
inline constexpr std::string_view update_platformworkloadidentityfederationrule_path = "/organization/workload_identity_providers/{workload_identity_provider_id}/federation_rules/{workload_identity_federation_rule_id}";
inline constexpr std::string_view update_platformworkloadidentityprovider_path = "/organization/workload_identity_providers/{workload_identity_provider_id}";
inline constexpr std::string_view update_skill_default_version_path = "/skills/{skill_id}";
inline constexpr std::string_view update_webhook_endpoint_path = "/webhook_endpoints/{webhook_endpoint_id}";
inline constexpr std::string_view updateorganizationspendlimit_path = "/organization/spend_limit";
inline constexpr std::string_view updateprojectservicetiersettings_path = "/organization/projects/{project_id}/service_tier_settings";
inline constexpr std::string_view updateprojectspendlimit_path = "/organization/projects/{project_id}/spend_limit";
inline constexpr std::string_view validateanexternalkeyconfigfortheuser_sorganization_path = "/organization/external_keys/{external_key_id}/validate";
inline constexpr std::string_view validateanexternalstorageconfiguration_path = "/organization/external_storage/{external_storage_id}/validate";
inline constexpr std::string_view accept_live_session_path = "/live/sessions/{session_id}/accept";
inline constexpr std::string_view accept_realtime_call_path = "/realtime/calls/{call_id}/accept";
inline constexpr std::string_view activate_organization_certificates_path = "/organization/certificates/activate";
inline constexpr std::string_view activate_project_certificates_path = "/organization/projects/{project_id}/certificates/activate";
inline constexpr std::string_view add_group_user_path = "/organization/groups/{group_id}/users";
inline constexpr std::string_view add_project_group_path = "/organization/projects/{project_id}/groups";
inline constexpr std::string_view add_upload_part_path = "/uploads/{upload_id}/parts";
inline constexpr std::string_view admin_api_keys_create_path = "/organization/admin_api_keys";
inline constexpr std::string_view admin_api_keys_delete_path = "/organization/admin_api_keys/{key_id}";
inline constexpr std::string_view admin_api_keys_get_path = "/organization/admin_api_keys/{key_id}";
inline constexpr std::string_view admin_api_keys_list_path = "/organization/admin_api_keys";
inline constexpr std::string_view archive_project_path = "/organization/projects/{project_id}/archive";
inline constexpr std::string_view assign_group_role_path = "/organization/groups/{group_id}/roles";
inline constexpr std::string_view assign_project_group_role_path = "/projects/{project_id}/groups/{group_id}/roles";
inline constexpr std::string_view assign_project_user_role_path = "/projects/{project_id}/users/{user_id}/roles";
inline constexpr std::string_view assign_user_role_path = "/organization/users/{user_id}/roles";
inline constexpr std::string_view beta_compactconversation_path = "/responses/compact";
inline constexpr std::string_view beta_getinputtokencounts_path = "/responses/input_tokens";
inline constexpr std::string_view beta_cancel_response_path = "/responses/{response_id}/cancel";
inline constexpr std::string_view beta_create_response_path = "/responses";
inline constexpr std::string_view beta_delete_response_path = "/responses/{response_id}";
inline constexpr std::string_view beta_get_response_path = "/responses/{response_id}";
inline constexpr std::string_view beta_list_input_items_path = "/responses/{response_id}/input_items";
inline constexpr std::string_view cancel_batch_path = "/batches/{batch_id}/cancel";
inline constexpr std::string_view cancel_eval_run_path = "/evals/{eval_id}/runs/{run_id}/cancel";
inline constexpr std::string_view cancel_fine_tuning_job_path = "/fine_tuning/jobs/{fine_tuning_job_id}/cancel";
inline constexpr std::string_view cancel_response_path = "/responses/{response_id}/cancel";
inline constexpr std::string_view cancel_run_path = "/threads/{thread_id}/runs/{run_id}/cancel";
inline constexpr std::string_view cancel_upload_path = "/uploads/{upload_id}/cancel";
inline constexpr std::string_view cancel_vector_store_file_batch_path = "/vector_stores/{vector_store_id}/file_batches/{batch_id}/cancel";
inline constexpr std::string_view complete_upload_path = "/uploads/{upload_id}/complete";
inline constexpr std::string_view create_group_path = "/organization/groups";
inline constexpr std::string_view create_live_path = "/live/sessions";
inline constexpr std::string_view create_organization_spend_alert_path = "/organization/spend_alerts";
inline constexpr std::string_view create_project_path = "/organization/projects";
inline constexpr std::string_view create_project_role_path = "/projects/{project_id}/roles";
inline constexpr std::string_view create_project_service_account_path = "/organization/projects/{project_id}/service_accounts";
inline constexpr std::string_view create_project_spend_alert_path = "/organization/projects/{project_id}/spend_alerts";
inline constexpr std::string_view create_project_user_path = "/organization/projects/{project_id}/users";
inline constexpr std::string_view create_realtime_call_path = "/realtime/calls";
inline constexpr std::string_view create_realtime_client_secret_path = "/realtime/client_secrets";
inline constexpr std::string_view create_realtime_session_path = "/realtime/sessions";
inline constexpr std::string_view create_realtime_transcription_session_path = "/realtime/transcription_sessions";
inline constexpr std::string_view create_realtime_translation_client_secret_path = "/realtime/translations/client_secrets";
inline constexpr std::string_view create_role_path = "/organization/roles";
inline constexpr std::string_view create_agent_path = "/agents";
inline constexpr std::string_view create_agent_automation_path = "/agents/automations";
inline constexpr std::string_view create_agent_automation_invocation_path = "/agents/automations/{automation_id}/invocations";
inline constexpr std::string_view create_agent_environment_path = "/agents/environments";
inline constexpr std::string_view create_agent_environment_file_path = "/agents/environments/{environment_id}/files";
inline constexpr std::string_view create_agent_environment_template_path = "/agents/environments/templates";
inline constexpr std::string_view create_agent_session_path = "/agents/sessions";
inline constexpr std::string_view create_agent_session_events_path = "/agents/sessions/{session_id}/events";
inline constexpr std::string_view create_assistant_path = "/assistants";
inline constexpr std::string_view create_batch_path = "/batches";
inline constexpr std::string_view create_chat_completion_path = "/chat/completions";
inline constexpr std::string_view create_completion_path = "/completions";
inline constexpr std::string_view create_conversation_path = "/conversations";
inline constexpr std::string_view create_conversation_items_path = "/conversations/{conversation_id}/items";
inline constexpr std::string_view create_decision_path = "/decisions";
inline constexpr std::string_view create_embedding_path = "/embeddings";
inline constexpr std::string_view create_eval_path = "/evals";
inline constexpr std::string_view create_eval_run_path = "/evals/{eval_id}/runs";
inline constexpr std::string_view create_file_path = "/files";
inline constexpr std::string_view create_fine_tuning_checkpoint_permission_path = "/fine_tuning/checkpoints/{fine_tuned_model_checkpoint}/permissions";
inline constexpr std::string_view create_fine_tuning_job_path = "/fine_tuning/jobs";
inline constexpr std::string_view create_image_path = "/images/generations";
inline constexpr std::string_view create_image_edit_path = "/images/edits";
inline constexpr std::string_view create_image_variation_path = "/images/variations";
inline constexpr std::string_view create_message_path = "/threads/{thread_id}/messages";
inline constexpr std::string_view create_moderation_path = "/moderations";
inline constexpr std::string_view create_response_path = "/responses";
inline constexpr std::string_view create_run_path = "/threads/{thread_id}/runs";
inline constexpr std::string_view create_speech_path = "/audio/speech";
inline constexpr std::string_view create_thread_path = "/threads";
inline constexpr std::string_view create_thread_and_run_path = "/threads/runs";
inline constexpr std::string_view create_transcription_path = "/audio/transcriptions";
inline constexpr std::string_view create_translation_path = "/audio/translations";
inline constexpr std::string_view create_upload_path = "/uploads";
inline constexpr std::string_view create_vault_path = "/vaults";
inline constexpr std::string_view create_vault_credential_path = "/vaults/{vault_id}/credentials";
inline constexpr std::string_view create_vector_store_path = "/vector_stores";
inline constexpr std::string_view create_vector_store_file_path = "/vector_stores/{vector_store_id}/files";
inline constexpr std::string_view create_vector_store_file_batch_path = "/vector_stores/{vector_store_id}/file_batches";
inline constexpr std::string_view create_video_path = "/videos";
inline constexpr std::string_view create_voice_path = "/audio/voices";
inline constexpr std::string_view create_voice_consent_path = "/audio/voice_consents";
inline constexpr std::string_view deactivate_organization_certificates_path = "/organization/certificates/deactivate";
inline constexpr std::string_view deactivate_project_certificates_path = "/organization/projects/{project_id}/certificates/deactivate";
inline constexpr std::string_view delete_group_path = "/organization/groups/{group_id}";
inline constexpr std::string_view delete_invite_path = "/organization/invites/{invite_id}";
inline constexpr std::string_view delete_organization_spend_alert_path = "/organization/spend_alerts/{alert_id}";
inline constexpr std::string_view delete_project_api_key_path = "/organization/projects/{project_id}/api_keys/{api_key_id}";
inline constexpr std::string_view delete_project_model_permissions_path = "/organization/projects/{project_id}/model_permissions";
inline constexpr std::string_view delete_project_role_path = "/projects/{project_id}/roles/{role_id}";
inline constexpr std::string_view delete_project_service_account_path = "/organization/projects/{project_id}/service_accounts/{service_account_id}";
inline constexpr std::string_view delete_project_spend_alert_path = "/organization/projects/{project_id}/spend_alerts/{alert_id}";
inline constexpr std::string_view delete_project_user_path = "/organization/projects/{project_id}/users/{user_id}";
inline constexpr std::string_view delete_role_path = "/organization/roles/{role_id}";
inline constexpr std::string_view delete_user_path = "/organization/users/{user_id}";
inline constexpr std::string_view delete_agent_path = "/agents/{agent_id}";
inline constexpr std::string_view delete_agent_automation_path = "/agents/automations/{automation_id}";
inline constexpr std::string_view delete_agent_environment_template_path = "/agents/environments/templates/{environment_template_id}";
inline constexpr std::string_view delete_agent_session_path = "/agents/sessions/{session_id}";
inline constexpr std::string_view delete_agent_session_artifact_path = "/agents/sessions/{session_id}/artifacts/{artifact_id}";
inline constexpr std::string_view delete_assistant_path = "/assistants/{assistant_id}";
inline constexpr std::string_view delete_certificate_path = "/organization/certificates/{certificate_id}";
inline constexpr std::string_view delete_chat_completion_path = "/chat/completions/{completion_id}";
inline constexpr std::string_view delete_conversation_path = "/conversations/{conversation_id}";
inline constexpr std::string_view delete_conversation_item_path = "/conversations/{conversation_id}/items/{item_id}";
inline constexpr std::string_view delete_eval_path = "/evals/{eval_id}";
inline constexpr std::string_view delete_eval_run_path = "/evals/{eval_id}/runs/{run_id}";
inline constexpr std::string_view delete_file_path = "/files/{file_id}";
inline constexpr std::string_view delete_fine_tuning_checkpoint_permission_path = "/fine_tuning/checkpoints/{fine_tuned_model_checkpoint}/permissions/{permission_id}";
inline constexpr std::string_view delete_message_path = "/threads/{thread_id}/messages/{message_id}";
inline constexpr std::string_view delete_model_path = "/models/{model}";
inline constexpr std::string_view delete_response_path = "/responses/{response_id}";
inline constexpr std::string_view delete_thread_path = "/threads/{thread_id}";
inline constexpr std::string_view delete_vault_path = "/vaults/{vault_id}";
inline constexpr std::string_view delete_vault_credential_path = "/vaults/{vault_id}/credentials/{credential_id}";
inline constexpr std::string_view delete_vector_store_path = "/vector_stores/{vector_store_id}";
inline constexpr std::string_view delete_vector_store_file_path = "/vector_stores/{vector_store_id}/files/{file_id}";
inline constexpr std::string_view delete_voice_path = "/audio/voices/{voice_id}";
inline constexpr std::string_view delete_voice_consent_path = "/audio/voice_consents/{consent_id}";
inline constexpr std::string_view download_live_recording_path = "/live/sessions/{session_id}/content";
inline constexpr std::string_view download_file_path = "/files/{file_id}/content";
inline constexpr std::string_view fork_live_session_path = "/live/sessions/{session_id}/fork";
inline constexpr std::string_view get_agent_automation_path = "/agents/automations/{automation_id}";
inline constexpr std::string_view get_agent_automation_invocation_path = "/agents/automations/{automation_id}/invocations/{invocation_id}";
inline constexpr std::string_view get_assistant_path = "/assistants/{assistant_id}";
inline constexpr std::string_view get_certificate_path = "/organization/certificates/{certificate_id}";
inline constexpr std::string_view get_chat_completion_path = "/chat/completions/{completion_id}";
inline constexpr std::string_view get_chat_completion_messages_path = "/chat/completions/{completion_id}/messages";
inline constexpr std::string_view get_conversation_path = "/conversations/{conversation_id}";
inline constexpr std::string_view get_conversation_item_path = "/conversations/{conversation_id}/items/{item_id}";
inline constexpr std::string_view get_eval_path = "/evals/{eval_id}";
inline constexpr std::string_view get_eval_run_path = "/evals/{eval_id}/runs/{run_id}";
inline constexpr std::string_view get_eval_run_output_item_path = "/evals/{eval_id}/runs/{run_id}/output_items/{output_item_id}";
inline constexpr std::string_view get_eval_run_output_items_path = "/evals/{eval_id}/runs/{run_id}/output_items";
inline constexpr std::string_view get_eval_runs_path = "/evals/{eval_id}/runs";
inline constexpr std::string_view get_message_path = "/threads/{thread_id}/messages/{message_id}";
inline constexpr std::string_view get_response_path = "/responses/{response_id}";
inline constexpr std::string_view get_run_path = "/threads/{thread_id}/runs/{run_id}";
inline constexpr std::string_view get_run_step_path = "/threads/{thread_id}/runs/{run_id}/steps/{step_id}";
inline constexpr std::string_view get_thread_path = "/threads/{thread_id}";
inline constexpr std::string_view get_vector_store_path = "/vector_stores/{vector_store_id}";
inline constexpr std::string_view get_vector_store_file_path = "/vector_stores/{vector_store_id}/files/{file_id}";
inline constexpr std::string_view get_vector_store_file_batch_path = "/vector_stores/{vector_store_id}/file_batches/{batch_id}";
inline constexpr std::string_view get_voice_consent_path = "/audio/voice_consents/{consent_id}";
inline constexpr std::string_view hangup_live_session_path = "/live/sessions/{session_id}/hangup";
inline constexpr std::string_view hangup_realtime_call_path = "/realtime/calls/{call_id}/hangup";
inline constexpr std::string_view invite_user_path = "/organization/invites";
inline constexpr std::string_view list_audit_logs_path = "/organization/audit_logs";
inline constexpr std::string_view list_group_role_assignments_path = "/organization/groups/{group_id}/roles";
inline constexpr std::string_view list_group_users_path = "/organization/groups/{group_id}/users";
inline constexpr std::string_view list_groups_path = "/organization/groups";
inline constexpr std::string_view list_invites_path = "/organization/invites";
inline constexpr std::string_view list_organization_spend_alerts_path = "/organization/spend_alerts";
inline constexpr std::string_view list_project_api_keys_path = "/organization/projects/{project_id}/api_keys";
inline constexpr std::string_view list_project_group_role_assignments_path = "/projects/{project_id}/groups/{group_id}/roles";
inline constexpr std::string_view list_project_groups_path = "/organization/projects/{project_id}/groups";
inline constexpr std::string_view list_project_rate_limits_path = "/organization/projects/{project_id}/rate_limits";
inline constexpr std::string_view list_project_roles_path = "/projects/{project_id}/roles";
inline constexpr std::string_view list_project_service_accounts_path = "/organization/projects/{project_id}/service_accounts";
inline constexpr std::string_view list_project_spend_alerts_path = "/organization/projects/{project_id}/spend_alerts";
inline constexpr std::string_view list_project_user_role_assignments_path = "/projects/{project_id}/users/{user_id}/roles";
inline constexpr std::string_view list_project_users_path = "/organization/projects/{project_id}/users";
inline constexpr std::string_view list_projects_path = "/organization/projects";
inline constexpr std::string_view list_roles_path = "/organization/roles";
inline constexpr std::string_view list_user_role_assignments_path = "/organization/users/{user_id}/roles";
inline constexpr std::string_view list_users_path = "/organization/users";
inline constexpr std::string_view list_agent_automation_invocations_path = "/agents/automations/{automation_id}/invocations";
inline constexpr std::string_view list_agent_automations_path = "/agents/automations";
inline constexpr std::string_view list_agent_environment_files_path = "/agents/environments/{environment_id}/files";
inline constexpr std::string_view list_agent_environment_templates_path = "/agents/environments/templates";
inline constexpr std::string_view list_agent_environments_path = "/agents/environments";
inline constexpr std::string_view list_agent_session_artifacts_path = "/agents/sessions/{session_id}/artifacts";
inline constexpr std::string_view list_agent_session_events_path = "/agents/sessions/{session_id}/events";
inline constexpr std::string_view list_agent_session_items_path = "/agents/sessions/{session_id}/items";
inline constexpr std::string_view list_agent_session_subagent_items_path = "/agents/sessions/{session_id}/subagents/{subagent_id}/items";
inline constexpr std::string_view list_agent_session_subagent_turn_items_path = "/agents/sessions/{session_id}/subagents/{subagent_id}/turns/{turn_id}/items";
inline constexpr std::string_view list_agent_session_subagent_turns_path = "/agents/sessions/{session_id}/subagents/{subagent_id}/turns";
inline constexpr std::string_view list_agent_session_subagents_path = "/agents/sessions/{session_id}/subagents";
inline constexpr std::string_view list_agent_session_traces_path = "/agents/sessions/{session_id}/traces";
inline constexpr std::string_view list_agent_session_turn_items_path = "/agents/sessions/{session_id}/turns/{turn_id}/items";
inline constexpr std::string_view list_agent_session_turns_path = "/agents/sessions/{session_id}/turns";
inline constexpr std::string_view list_agent_sessions_path = "/agents/sessions";
inline constexpr std::string_view list_agents_path = "/agents";
inline constexpr std::string_view list_assistants_path = "/assistants";
inline constexpr std::string_view list_batches_path = "/batches";
inline constexpr std::string_view list_chat_completions_path = "/chat/completions";
inline constexpr std::string_view list_conversation_items_path = "/conversations/{conversation_id}/items";
inline constexpr std::string_view list_evals_path = "/evals";
inline constexpr std::string_view list_files_path = "/files";
inline constexpr std::string_view list_files_in_vector_store_batch_path = "/vector_stores/{vector_store_id}/file_batches/{batch_id}/files";
inline constexpr std::string_view list_fine_tuning_checkpoint_permissions_path = "/fine_tuning/checkpoints/{fine_tuned_model_checkpoint}/permissions";
inline constexpr std::string_view list_fine_tuning_events_path = "/fine_tuning/jobs/{fine_tuning_job_id}/events";
inline constexpr std::string_view list_fine_tuning_job_checkpoints_path = "/fine_tuning/jobs/{fine_tuning_job_id}/checkpoints";
inline constexpr std::string_view list_input_items_path = "/responses/{response_id}/input_items";
inline constexpr std::string_view list_messages_path = "/threads/{thread_id}/messages";
inline constexpr std::string_view list_models_path = "/models";
inline constexpr std::string_view list_organization_certificates_path = "/organization/certificates";
inline constexpr std::string_view list_paginated_fine_tuning_jobs_path = "/fine_tuning/jobs";
inline constexpr std::string_view list_project_certificates_path = "/organization/projects/{project_id}/certificates";
inline constexpr std::string_view list_run_steps_path = "/threads/{thread_id}/runs/{run_id}/steps";
inline constexpr std::string_view list_runs_path = "/threads/{thread_id}/runs";
inline constexpr std::string_view list_vault_credentials_path = "/vaults/{vault_id}/credentials";
inline constexpr std::string_view list_vaults_path = "/vaults";
inline constexpr std::string_view list_vector_store_files_path = "/vector_stores/{vector_store_id}/files";
inline constexpr std::string_view list_vector_stores_path = "/vector_stores";
inline constexpr std::string_view list_voice_consents_path = "/audio/voice_consents";
inline constexpr std::string_view modify_project_path = "/organization/projects/{project_id}";
inline constexpr std::string_view modify_project_user_path = "/organization/projects/{project_id}/users/{user_id}";
inline constexpr std::string_view modify_user_path = "/organization/users/{user_id}";
inline constexpr std::string_view modify_assistant_path = "/assistants/{assistant_id}";
inline constexpr std::string_view modify_certificate_path = "/organization/certificates/{certificate_id}";
inline constexpr std::string_view modify_message_path = "/threads/{thread_id}/messages/{message_id}";
inline constexpr std::string_view modify_run_path = "/threads/{thread_id}/runs/{run_id}";
inline constexpr std::string_view modify_thread_path = "/threads/{thread_id}";
inline constexpr std::string_view modify_vector_store_path = "/vector_stores/{vector_store_id}";
inline constexpr std::string_view pause_agent_automation_path = "/agents/automations/{automation_id}/pause";
inline constexpr std::string_view pause_fine_tuning_job_path = "/fine_tuning/jobs/{fine_tuning_job_id}/pause";
inline constexpr std::string_view refer_live_session_path = "/live/sessions/{session_id}/refer";
inline constexpr std::string_view refer_realtime_call_path = "/realtime/calls/{call_id}/refer";
inline constexpr std::string_view reject_live_session_path = "/live/sessions/{session_id}/reject";
inline constexpr std::string_view reject_realtime_call_path = "/realtime/calls/{call_id}/reject";
inline constexpr std::string_view remove_group_user_path = "/organization/groups/{group_id}/users/{user_id}";
inline constexpr std::string_view remove_project_group_path = "/organization/projects/{project_id}/groups/{group_id}";
inline constexpr std::string_view resume_agent_automation_path = "/agents/automations/{automation_id}/resume";
inline constexpr std::string_view resume_fine_tuning_job_path = "/fine_tuning/jobs/{fine_tuning_job_id}/resume";
inline constexpr std::string_view retrieve_group_path = "/organization/groups/{group_id}";
inline constexpr std::string_view retrieve_group_role_path = "/organization/groups/{group_id}/roles/{role_id}";
inline constexpr std::string_view retrieve_group_user_path = "/organization/groups/{group_id}/users/{user_id}";
inline constexpr std::string_view retrieve_invite_path = "/organization/invites/{invite_id}";
inline constexpr std::string_view retrieve_organization_data_retention_path = "/organization/data_retention";
inline constexpr std::string_view retrieve_organization_spend_alert_path = "/organization/spend_alerts/{alert_id}";
inline constexpr std::string_view retrieve_project_path = "/organization/projects/{project_id}";
inline constexpr std::string_view retrieve_project_api_key_path = "/organization/projects/{project_id}/api_keys/{api_key_id}";
inline constexpr std::string_view retrieve_project_data_retention_path = "/organization/projects/{project_id}/data_retention";
inline constexpr std::string_view retrieve_project_group_path = "/organization/projects/{project_id}/groups/{group_id}";
inline constexpr std::string_view retrieve_project_group_role_path = "/projects/{project_id}/groups/{group_id}/roles/{role_id}";
inline constexpr std::string_view retrieve_project_hosted_tool_permissions_path = "/organization/projects/{project_id}/hosted_tool_permissions";
inline constexpr std::string_view retrieve_project_model_permissions_path = "/organization/projects/{project_id}/model_permissions";
inline constexpr std::string_view retrieve_project_role_path = "/projects/{project_id}/roles/{role_id}";
inline constexpr std::string_view retrieve_project_service_account_path = "/organization/projects/{project_id}/service_accounts/{service_account_id}";
inline constexpr std::string_view retrieve_project_spend_alert_path = "/organization/projects/{project_id}/spend_alerts/{alert_id}";
inline constexpr std::string_view retrieve_project_user_path = "/organization/projects/{project_id}/users/{user_id}";
inline constexpr std::string_view retrieve_project_user_role_path = "/projects/{project_id}/users/{user_id}/roles/{role_id}";
inline constexpr std::string_view retrieve_role_path = "/organization/roles/{role_id}";
inline constexpr std::string_view retrieve_user_path = "/organization/users/{user_id}";
inline constexpr std::string_view retrieve_user_role_path = "/organization/users/{user_id}/roles/{role_id}";
inline constexpr std::string_view retrieve_agent_path = "/agents/{agent_id}";
inline constexpr std::string_view retrieve_agent_environment_path = "/agents/environments/{environment_id}";
inline constexpr std::string_view retrieve_agent_environment_template_path = "/agents/environments/templates/{environment_template_id}";
inline constexpr std::string_view retrieve_agent_session_path = "/agents/sessions/{session_id}";
inline constexpr std::string_view retrieve_agent_session_artifact_path = "/agents/sessions/{session_id}/artifacts/{artifact_id}";
inline constexpr std::string_view retrieve_agent_session_artifact_content_path = "/agents/sessions/{session_id}/artifacts/{artifact_id}/content";
inline constexpr std::string_view retrieve_agent_session_subagent_path = "/agents/sessions/{session_id}/subagents/{subagent_id}";
inline constexpr std::string_view retrieve_agent_session_subagent_turn_path = "/agents/sessions/{session_id}/subagents/{subagent_id}/turns/{turn_id}";
inline constexpr std::string_view retrieve_agent_session_turn_path = "/agents/sessions/{session_id}/turns/{turn_id}";
inline constexpr std::string_view retrieve_batch_path = "/batches/{batch_id}";
inline constexpr std::string_view retrieve_file_path = "/files/{file_id}";
inline constexpr std::string_view retrieve_fine_tuning_job_path = "/fine_tuning/jobs/{fine_tuning_job_id}";
inline constexpr std::string_view retrieve_model_path = "/models/{model}";
inline constexpr std::string_view retrieve_vault_path = "/vaults/{vault_id}";
inline constexpr std::string_view retrieve_vault_credential_path = "/vaults/{vault_id}/credentials/{credential_id}";
inline constexpr std::string_view retrieve_vector_store_file_content_path = "/vector_stores/{vector_store_id}/files/{file_id}/content";
inline constexpr std::string_view rotate_vault_credential_path = "/vaults/{vault_id}/credentials/{credential_id}";
inline constexpr std::string_view run_grader_path = "/fine_tuning/alpha/graders/run";
inline constexpr std::string_view search_vector_store_path = "/vector_stores/{vector_store_id}/search";
inline constexpr std::string_view submit_tool_ouputs_to_run_path = "/threads/{thread_id}/runs/{run_id}/submit_tool_outputs";
inline constexpr std::string_view unassign_group_role_path = "/organization/groups/{group_id}/roles/{role_id}";
inline constexpr std::string_view unassign_project_group_role_path = "/projects/{project_id}/groups/{group_id}/roles/{role_id}";
inline constexpr std::string_view unassign_project_user_role_path = "/projects/{project_id}/users/{user_id}/roles/{role_id}";
inline constexpr std::string_view unassign_user_role_path = "/organization/users/{user_id}/roles/{role_id}";
inline constexpr std::string_view update_group_path = "/organization/groups/{group_id}";
inline constexpr std::string_view update_organization_data_retention_path = "/organization/data_retention";
inline constexpr std::string_view update_organization_spend_alert_path = "/organization/spend_alerts/{alert_id}";
inline constexpr std::string_view update_project_api_key_path = "/organization/projects/{project_id}/api_keys/{api_key_id}";
inline constexpr std::string_view update_project_data_retention_path = "/organization/projects/{project_id}/data_retention";
inline constexpr std::string_view update_project_hosted_tool_permissions_path = "/organization/projects/{project_id}/hosted_tool_permissions";
inline constexpr std::string_view update_project_model_permissions_path = "/organization/projects/{project_id}/model_permissions";
inline constexpr std::string_view update_project_rate_limits_path = "/organization/projects/{project_id}/rate_limits/{rate_limit_id}";
inline constexpr std::string_view update_project_role_path = "/projects/{project_id}/roles/{role_id}";
inline constexpr std::string_view update_project_service_account_path = "/organization/projects/{project_id}/service_accounts/{service_account_id}";
inline constexpr std::string_view update_project_spend_alert_path = "/organization/projects/{project_id}/spend_alerts/{alert_id}";
inline constexpr std::string_view update_role_path = "/organization/roles/{role_id}";
inline constexpr std::string_view update_agent_path = "/agents/{agent_id}";
inline constexpr std::string_view update_agent_automation_path = "/agents/automations/{automation_id}";
inline constexpr std::string_view update_agent_environment_template_path = "/agents/environments/templates/{environment_template_id}";
inline constexpr std::string_view update_agent_session_path = "/agents/sessions/{session_id}";
inline constexpr std::string_view update_chat_completion_path = "/chat/completions/{completion_id}";
inline constexpr std::string_view update_conversation_path = "/conversations/{conversation_id}";
inline constexpr std::string_view update_eval_path = "/evals/{eval_id}";
inline constexpr std::string_view update_vault_path = "/vaults/{vault_id}";
inline constexpr std::string_view update_vector_store_file_attributes_path = "/vector_stores/{vector_store_id}/files/{file_id}";
inline constexpr std::string_view update_voice_consent_path = "/audio/voice_consents/{consent_id}";
inline constexpr std::string_view upload_certificate_path = "/organization/certificates";
inline constexpr std::string_view usage_audio_speeches_path = "/organization/usage/audio_speeches";
inline constexpr std::string_view usage_audio_transcriptions_path = "/organization/usage/audio_transcriptions";
inline constexpr std::string_view usage_code_interpreter_sessions_path = "/organization/usage/code_interpreter_sessions";
inline constexpr std::string_view usage_completions_path = "/organization/usage/completions";
inline constexpr std::string_view usage_costs_path = "/organization/costs";
inline constexpr std::string_view usage_embeddings_path = "/organization/usage/embeddings";
inline constexpr std::string_view usage_file_search_calls_path = "/organization/usage/file_search_calls";
inline constexpr std::string_view usage_images_path = "/organization/usage/images";
inline constexpr std::string_view usage_moderations_path = "/organization/usage/moderations";
inline constexpr std::string_view usage_vector_stores_path = "/organization/usage/vector_stores";
inline constexpr std::string_view usage_web_search_calls_path = "/organization/usage/web_search_calls";
inline constexpr std::string_view validate_grader_path = "/fine_tuning/alpha/graders/validate";

inline const Endpoint *
find (std::string_view operation_id) noexcept
{
  for (const auto &endpoint : endpoints)
    if (endpoint.operation_id == operation_id)
      return &endpoint;
  return nullptr;
}
} // namespace openapipp::low::generated
