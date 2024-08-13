// First, install the required packages using npm
// npm install express multer

// Now, create your server file (e.g., server.js)

const multer = require('multer');
const fs = require('fs');
const path = require('path');
const morgan = require('morgan'); // Add morgan

var privateKey  = fs.readFileSync('./security/cert.key', 'utf8');
var certificate = fs.readFileSync('./security/cert.pem', 'utf8');
var credentials = {key: privateKey, cert: certificate};
const express = require('express');

const app = express();
app.disable('x-powered-by');

const httpsport = 3000;
const host = '0.0.0.0';

// Use morgan middleware for logging
app.use(morgan('dev'));

// Set up storage for multer
const storage = multer.diskStorage({
  destination: function (req, file, cb) {
    cb(null, 'upload/'); // Specify the directory where files will be uploaded
  },
  filename: function (req, file, cb) {
    cb(null, file.originalname);
  },
});

const upload = multer({ 
  storage: storage,
  limits: {
    fileSize: 10 * 1024 * 1024, // Limit file size to 10MB
    fields: 10 // Limit the number of non-file fields to 10
  }
});

// Serve HTML form for file upload
app.get('/', (req, res) => {
  res.sendFile(path.join(__dirname, 'index.html'));
});

// Handle file upload
app.post('/upload', upload.array('file',10), (req, res) => {
  if(!req.file) {
    return res.status(400).send('No file uplaoded');
  }
  console.log('File uploaded successfully:',req.file.originalname);
  res.send('File uploaded successfully!');
});


app.get('/files', (req, res) => {
  const uploadDirectory = path.join(__dirname, 'upload');

  const fs = require('fs');
  fs.readdir(uploadDirectory, (err, files) => {
    if (err) {
      return res.status(500).send('Error reading upload directory');
    }

    res.json({ files });
  });
});

const UPLOAD_DIR = path.join(__dirname, 'upload');
const FRAGMENT_DURATION = 16.0; // in seconds
const SEGMENTS_PER_PLAYLIST = 60 * 60 / FRAGMENT_DURATION; // 60 minutes in seconds
app.use(express.static(UPLOAD_DIR));


// Generate HLS playlist
function generatePlaylist() {
    const files = fs.readdirSync(UPLOAD_DIR);
    const sortedFiles = files.filter(file => file.endsWith('.mp4')).sort();

    let segments = '';
    sortedFiles.forEach((file, index) => {
        segments += `#EXTINF:${FRAGMENT_DURATION}\n`;
        segments += `${file}\n`;
        segments += `#EXT-X-DISCONTINUITY\n`;


        if ((index + 1) % SEGMENTS_PER_PLAYLIST === 0 || index === sortedFiles.length - 1) {
            //const playlistContent = `#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-TARGETDURATION:16\n${segments}`;
            let playlistContent = `#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-INDEPENDENT-SEGMENTS\n#EXT-X-TARGETDURATION:16\n`;
            playlistContent+=`#EXT-X-MEDIA:AUTOSELECT=YES,FORCED=NO,TYPE=AUDIO,GROUP-ID="audio",DEFAULT=NO,NAME="audio"\n`
            playlistContent+=`#EXT-X-STREAM-INF:CODECS="avc1.4d4020,mp4a.40.2",RESOLUTION=1280x720,FRAME-RATE=10.02,BANDWIDTH=235412,AUDIO="audio"\n${segments}`

            fs.writeFileSync(path.join(UPLOAD_DIR, 'playlist.m3u8'), playlistContent);
            segments = '';
        }
    });
}

// Endpoint to generate HLS manifest
app.get('/manifest.m3u8', (req, res) => {
  const playlistPath = path.join(UPLOAD_DIR, 'playlist.m3u8');
  if (fs.existsSync(playlistPath)) {
      const playlist = fs.readFileSync(playlistPath, 'utf8');
      res.header('Content-Type', 'application/vnd.apple.mpegurl');
      res.send(playlist);
  } else {
      res.status(404).send('Playlist not found');
  }
});

app.get('/createplaylist', (req, res) => {
  // Generate playlist initially
  console.log(`generating playlist`);
  generatePlaylist();
  res.send('playlist created successfully!');
});

//var httpServer = http.createServer(app);
var httpsServer = https.createServer(credentials, app);

httpsServer.listen(httpsport);
console.log(`Server is running at ${host}:${httpsport}`);
