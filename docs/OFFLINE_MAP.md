# Offline endpoint locations

The map uses bundled Natural Earth land outlines and performs no online IP lookup,
DNS resolution, map-tile request or upload. A location is displayed only when an
observed socket's remote address matches a user-imported prefix. Private,
loopback, link-local, reserved and documentation ranges stay unmapped.
Coordinates indicate approximate infrastructure locations, never a person's
location. Unknown endpoints are not assigned a country centroid.

Import a UTF-8 JSON file with this structure from Network:

    {
      "version": 1,
      "source": "Dataset name, date and attribution required by its license",
      "records": [
        {
          "cidr": "YOUR_PUBLIC_IP_PREFIX",
          "latitude": 0.0,
          "longitude": 0.0,
          "label": "Location supplied by your licensed dataset"
        }
      ]
    }

Replace the illustrative prefix and coordinates with actual licensed data. No
sample endpoint locations are bundled. Longest prefix wins. Imports are limited
to 16 MiB / 100,000 entries and must have valid CIDRs and finite coordinates.
The dataset is saved locally beside the app database. Refresh the network
snapshot after importing; existing saved reports preserve their prior map data.
Enrichment is limited to the first 1,000 distinct remote endpoints per snapshot.
This format is not a direct MaxMind MMDB or arbitrary CSV reader.

The bundled 1:110m land GeoJSON is from Natural Earth:
https://github.com/nvkelso/natural-earth-vector/blob/master/geojson/ne_110m_land.geojson
Natural Earth data is public domain:
https://www.naturalearthdata.com/about/terms-of-use/
