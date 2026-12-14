Here are the direct dataset download pages and APIs for the major RxNorm alternatives that do **not** require a UMLS account (or at least have partially open/public datasets).

## OpenFDA

Public FDA drug/NDC/SPL datasets and APIs.

* Dataset/API portal:
  [OpenFDA Drug APIs](https://open.fda.gov/apis/drug/?utm_source=chatgpt.com)
* Bulk downloads:
  [OpenFDA Downloads](https://open.fda.gov/data/downloads/?utm_source=chatgpt.com)

Includes:

* NDC directory
* Drug labels (SPL)
* recalls
* adverse events

No account required.

---

## DrugCentral

Open-access PostgreSQL dumps, TSVs, SDFs, SMILES.

* Download page:
  [DrugCentral Downloads](https://drugcentral.org/download?utm_source=chatgpt.com)

Includes:

* full PostgreSQL dump
* target interaction datasets
* drug structures
* FDA/EMA/PMDA approved drug lists

([Drug Central][1])

---

## ATC (WHO Anatomical Therapeutic Chemical)

WHO drug classification system.

* Main ATC page:
  [WHO ATC/DDD Index](https://atcddd.fhi.no/atc_ddd_index/?utm_source=chatgpt.com)
* ATC downloads/info:
  [WHO ATC Guidelines and Downloads](https://www.whocc.no/atc_ddd_index_and_guidelines/?utm_source=chatgpt.com)

Good for:

* therapeutic classes
* analytics
* epidemiology

---

## DailyMed

FDA SPL + mappings + labels.

* Downloads:
  [DailyMed Downloads](https://dailymed.nlm.nih.gov/dailymed/spl-resources-all-drug-labels.cfm?utm_source=chatgpt.com)
* API docs:
  [DailyMed API](https://dailymed.nlm.nih.gov/dailymed/webservices-help/v2/spls_api.cfm?utm_source=chatgpt.com)

Includes:

* SPL XML
* NDC mappings
* RxCUI mappings
* package metadata

---

## OHDSI / OMOP Athena

Massive standardized vocabulary system.

* Athena portal:
  [OHDSI Athena](https://athena.ohdsi.org/?utm_source=chatgpt.com)

Includes:

* RxNorm
* SNOMED CT
* ICD10
* ATC
* LOINC
* mappings between them

Requires a free account, but not UMLS. Community discussions often recommend OMOP as an easier alternative workflow. ([omophub.github.io][2])

---

## RxNorm “No-License” Subset

This is important: RxNorm itself actually has a subset downloadable **without a license/account**.

Direct download:

* [RxNorm Current Prescribable Content (No License Required)](https://download.nlm.nih.gov/umls/kss/rxnorm/RxNorm_full_prescribe_current.zip?utm_source=chatgpt.com)

Official docs:

* [RxNorm Files Documentation](https://www.nlm.nih.gov/research/umls/rxnorm/docs/rxnormfiles.html?utm_source=chatgpt.com)

The “Current Prescribable Content” subset only includes:

* SAB=RXNORM
* SAB=MTHSPL

and explicitly states “no license required.” ([National Library of Medicine][3])

---

## SNOMED CT

Usually requires registration/license depending on country.

* International downloads:
  [SNOMED International Downloads](https://www.snomed.org/snomed-ct/get-snomed?utm_source=chatgpt.com)
* NHS England terminology APIs:
  [NHS Terminology Server FHIR APIs](https://digital.nhs.uk/developer/api-catalogue/terminology-server-fhir?utm_source=chatgpt.com)

Since you're in the UK, NHS access paths are often easier than UMLS-centric workflows. ([NHS England Digital][4])

---

## MeSH

Completely open biomedical vocabulary.

* Downloads:
  [MeSH Downloads](https://www.nlm.nih.gov/databases/download/mesh.html?utm_source=chatgpt.com)

Formats:

* XML
* RDF
* ASCII

---

## Best Fully-Open Stack

If you want a completely open local pipeline without IDs/accounts:

| Purpose           | Dataset     |
| ----------------- | ----------- |
| Drug products     | OpenFDA     |
| Labels/SPL        | DailyMed    |
| Classification    | ATC         |
| Rich metadata     | DrugCentral |
| Biomedical search | MeSH        |

And if you can tolerate a free account:

* OHDSI Athena becomes extremely powerful.

[1]: https://drugcentral.org/download?utm_source=chatgpt.com "Drug Central - Download"
[2]: https://omophub.github.io/omophub-R/?utm_source=chatgpt.com "R Client for the OMOPHub Medical Vocabulary API • omophub"
[3]: https://www.nlm.nih.gov/research/umls/rxnorm/docs/rxnormfiles.html?utm_source=chatgpt.com "RxNorm Files"
[4]: https://digital.nhs.uk/developer/api-catalogue/terminology-server-fhir?utm_source=chatgpt.com "Terminology Server - FHIR APIs - NHS England Digital"
